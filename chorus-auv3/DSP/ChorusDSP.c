#include "ChorusDSP.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define PI_D 3.14159265358979323846

// ---- Strojenie brzmienia -------------------------------------------------------------
// 512-stopniowy BBD przy zegarze ok. 60–200 kHz daje opóźnienie 512 / (2·f) ≈ 1,3–4,3 ms.

#define CENTER_DELAY_MS     2.8f
#define CHORUS_SWING_MS     1.0f   // chorus: 1,8 … 3,8 ms
#define VIB_MAX_SWING_MS    1.4f   // vibrato przy DEPTH = 1: 1,4 … 4,2 ms
#define CHORUS_RATE_MIN_HZ  0.42f  // INTENSITY 0 … 1 → 0,42 … 3,08 Hz (wykładniczo)
#define CHORUS_RATE_MAX_HZ  3.08f
#define VIB_RATE_MIN_HZ     3.08f  // VIB RATE 0 … 1 → 3,08 … 11,1 Hz
#define VIB_RATE_MAX_HZ     11.1f
#define LEVEL_MIN_DB       -24.0f
#define LEVEL_MAX_DB        6.0f
#define MONO_MIX_GAIN       0.65f  // suma czysty + efekt w wyjściu mono
#define HIGH_DRIVE          3.2f   // preamp High: ok. +10 dB przed nasyceniem
#define HIGH_MAKEUP         1.6f   // … i ok. +4 dB na wyjściu względem Normal
#define PRE_ASYM            0.15f  // asymetria preampu (parzyste harmoniczne)
#define PRE_LPF_HZ          8000.0 // filtr antyaliasingowy przed BBD
#define POST_LPF_HZ         7000.0 // filtr rekonstrukcyjny po BBD (4. rzędu)
#define DC_HPF_HZ           10.0
#define WET_HPF_HZ          40.0
#define SMOOTH_MS           30.0
#define MAX_DELAY_MS        10.0

// ---- Filtry ---------------------------------------------------------------------------

typedef struct { float b0, b1, b2, a1, a2, z1, z2; } Biquad;

static inline float bq_run(Biquad *f, float x) {
    float y = f->b0 * x + f->z1;
    f->z1 = f->b1 * x - f->a1 * y + f->z2;
    f->z2 = f->b2 * x - f->a2 * y;
    return y;
}

static void bq_lowpass(Biquad *f, double fs, double fc, double q) {
    double w = 2.0 * PI_D * fc / fs, c = cos(w), a = sin(w) / (2.0 * q), a0 = 1 + a;
    f->b0 = (float)((1 - c) / 2 / a0); f->b1 = (float)((1 - c) / a0); f->b2 = f->b0;
    f->a1 = (float)(-2 * c / a0); f->a2 = (float)((1 - a) / a0);
}

static void bq_clear(Biquad *f) { f->z1 = f->z2 = 0.0f; }

// Górnoprzepustowy 1. rzędu.
typedef struct { float x1, y1; } Hpf1;
static inline float hpf_run(Hpf1 *h, float a, float x) {
    float y = a * (h->y1 + x - h->x1);
    h->x1 = x; h->y1 = y;
    return y;
}

// ---- Stan -----------------------------------------------------------------------------

struct ChorusDSP {
    _Atomic float target[CHORUS_PARAM_COUNT];
    float value[CHORUS_PARAM_COUNT]; // wygładzone
    float smoothCoef, dcCoef, wetHpfCoef;

    double fs;
    int channels;
    float *line;
    int size, mask, writePos;
    float maxDelaySamples;
    float chorusPhase, vibPhase; // 0 … 1

    Biquad pre, post[2];
    Hpf1 dc, wetHp;
};

static const float kDefaults[CHORUS_PARAM_COUNT] = {
    0.80f, // LEVEL = 0 dB
    0.0f,  // INPUT Normal
    0.0f,  // MODE Chorus
    0.40f, // INTENSITY ≈ 1 Hz
    0.40f, // VIB RATE ≈ 5 Hz
    0.50f, // VIB DEPTH
    0.0f   // OUTPUT Mono
};

float chorus_default_param(int index) {
    return (index >= 0 && index < CHORUS_PARAM_COUNT) ? kDefaults[index] : 0.0f;
}

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

static int is_switch(int index) {
    return index == CHORUS_PARAM_INPUT || index == CHORUS_PARAM_MODE || index == CHORUS_PARAM_OUTPUT;
}

ChorusDSP *chorus_create(void) {
    ChorusDSP *d = (ChorusDSP *)calloc(1, sizeof(ChorusDSP));
    if (!d) return NULL;
    for (int i = 0; i < CHORUS_PARAM_COUNT; i++) {
        atomic_init(&d->target[i], kDefaults[i]);
        d->value[i] = kDefaults[i];
    }
    return d;
}

void chorus_destroy(ChorusDSP *d) {
    if (!d) return;
    free(d->line);
    free(d);
}

int chorus_prepare(ChorusDSP *d, double fs, int channels) {
    if (!d || fs <= 0.0 || channels < 1) return -1;
    if (channels > CHORUS_MAX_CHANNELS) channels = CHORUS_MAX_CHANNELS;

    int needed = (int)ceil(MAX_DELAY_MS * 0.001 * fs) + 8, size = 1;
    while (size < needed) size <<= 1;

    float *line = (float *)calloc((size_t)size, sizeof(float)); // wejście jest mono
    if (!line) return -1;
    free(d->line);
    d->line = line;
    d->size = size;
    d->mask = size - 1;
    d->fs = fs;
    d->channels = channels;
    d->maxDelaySamples = (float)(size - 4);

    d->smoothCoef = (float)exp(-1.0 / (SMOOTH_MS * 0.001 * fs));
    d->dcCoef = (float)exp(-2.0 * PI_D * DC_HPF_HZ / fs);
    d->wetHpfCoef = (float)exp(-2.0 * PI_D * WET_HPF_HZ / fs);

    double nyq = fs * 0.45; // filtry poniżej Nyquista także przy niskim próbkowaniu
    bq_lowpass(&d->pre, fs, fmin(PRE_LPF_HZ, nyq), 0.7071);
    bq_lowpass(&d->post[0], fs, fmin(POST_LPF_HZ, nyq), 0.5412); // Butterworth 4. rzędu
    bq_lowpass(&d->post[1], fs, fmin(POST_LPF_HZ, nyq), 1.3066);
    chorus_reset(d);
    return 0;
}

void chorus_reset(ChorusDSP *d) {
    if (!d) return;
    if (d->line) memset(d->line, 0, (size_t)d->size * sizeof(float));
    d->writePos = 0;
    d->chorusPhase = 0.25f; // środek trójkąta → opóźnienie = CENTER
    d->vibPhase = 0.0f;
    bq_clear(&d->pre); bq_clear(&d->post[0]); bq_clear(&d->post[1]);
    memset(&d->dc, 0, sizeof d->dc);
    memset(&d->wetHp, 0, sizeof d->wetHp);
    for (int i = 0; i < CHORUS_PARAM_COUNT; i++)
        d->value[i] = atomic_load_explicit(&d->target[i], memory_order_relaxed);
}

void chorus_set_param(ChorusDSP *d, int index, float v) {
    if (!d || index < 0 || index >= CHORUS_PARAM_COUNT) return;
    if (!(v == v)) return; // NaN
    v = clamp01(v);
    if (is_switch(index)) v = v >= 0.5f ? 1.0f : 0.0f;
    atomic_store_explicit(&d->target[index], v, memory_order_relaxed);
}

float chorus_get_param(const ChorusDSP *d, int index) {
    if (!d || index < 0 || index >= CHORUS_PARAM_COUNT) return 0.0f;
    return atomic_load_explicit((_Atomic float *)&d->target[index], memory_order_relaxed);
}

// Łagodne nasycenie (przybliżenie tanh).
static inline float soft_sat(float x) {
    if (x > 3.0f) x = 3.0f; else if (x < -3.0f) x = -3.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Preamp: asymetryczne nasycenie, mocniejsze w trybie High (przełączanie płynne).
static inline float preamp(float x, float high) {
    float drive = 1.0f + (HIGH_DRIVE - 1.0f) * high;
    float makeup = (1.0f + (HIGH_MAKEUP - 1.0f) * high) / drive;
    float y = soft_sat(drive * x + PRE_ASYM) - soft_sat(PRE_ASYM);
    return y * makeup;
}

// Interpolacja Hermite'a (4 punkty) – gładka zmiana wysokości bez „ziarna”.
static inline float read_hermite(const float *buf, int mask, int writePos, float delay) {
    float pos = (float)writePos - delay;
    int i = (int)floorf(pos);
    float t = pos - (float)i;
    float xm1 = buf[(i - 1) & mask], x0 = buf[i & mask], x1 = buf[(i + 1) & mask], x2 = buf[(i + 2) & mask];
    float c1 = 0.5f * (x1 - xm1);
    float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

void chorus_process(ChorusDSP *d, const float *const *in, float *const *out, int channels, int frames) {
    if (!d || !d->line || frames <= 0) return;
    if (channels > d->channels) channels = d->channels;
    if (channels < 1) return;

    float tgt[CHORUS_PARAM_COUNT];
    for (int p = 0; p < CHORUS_PARAM_COUNT; p++)
        tgt[p] = atomic_load_explicit(&d->target[p], memory_order_relaxed);

    const float sm = d->smoothCoef, fs = (float)d->fs, msToSamples = 0.001f * fs;
    const float chorusRateSpan = CHORUS_RATE_MAX_HZ / CHORUS_RATE_MIN_HZ;
    const float vibRateSpan = VIB_RATE_MAX_HZ / VIB_RATE_MIN_HZ;
    const float maxDelay = d->maxDelaySamples;
    float *v = d->value, *buf = d->line;

    for (int n = 0; n < frames; n++) {
        for (int p = 0; p < CHORUS_PARAM_COUNT; p++) v[p] = tgt[p] + sm * (v[p] - tgt[p]);
        const float vib = v[CHORUS_PARAM_MODE];

        // Oba LFO biegną cały czas – przełączenie trybu to płynne przejście, bez trzasku.
        d->chorusPhase += CHORUS_RATE_MIN_HZ * powf(chorusRateSpan, v[CHORUS_PARAM_INTENSITY]) / fs;
        if (d->chorusPhase >= 1.0f) d->chorusPhase -= 1.0f;
        d->vibPhase += VIB_RATE_MIN_HZ * powf(vibRateSpan, v[CHORUS_PARAM_VIB_RATE]) / fs;
        if (d->vibPhase >= 1.0f) d->vibPhase -= 1.0f;

        float tri = 1.0f - 4.0f * fabsf(d->chorusPhase - 0.5f);  // -1 … 1
        float sine = sinf(2.0f * (float)PI_D * d->vibPhase);       // -1 … 1
        float chorusMs = CHORUS_SWING_MS * tri;
        float vibMs = VIB_MAX_SWING_MS * v[CHORUS_PARAM_VIB_DEPTH] * sine;
        float delay = (CENTER_DELAY_MS + chorusMs + vib * (vibMs - chorusMs)) * msToSamples;
        if (delay < 2.0f) delay = 2.0f; else if (delay > maxDelay) delay = maxDelay;

        // Wejście mono (oryginał ma jedno wejście) → preamp.
        float x = channels == 2 ? 0.5f * (in[0][n] + in[1][n]) : in[0][n];
        float dry = hpf_run(&d->dc, d->dcCoef, preamp(x, v[CHORUS_PARAM_INPUT]));

        // Tor BBD: antyaliasing → linia → rekonstrukcja. Offset chroni przed denormalami.
        buf[d->writePos] = bq_run(&d->pre, dry) + 1e-18f;
        float wet = read_hermite(buf, d->mask, d->writePos, delay);
        wet = bq_run(&d->post[1], bq_run(&d->post[0], wet));
        wet = hpf_run(&d->wetHp, d->wetHpfCoef, wet);
        d->writePos = (d->writePos + 1) & d->mask;

        float levelDb = LEVEL_MIN_DB + (LEVEL_MAX_DB - LEVEL_MIN_DB) * v[CHORUS_PARAM_LEVEL];
        float level = powf(10.0f, levelDb / 20.0f);

        // Chorus: mono = czysty + efekt; vibrato: sam efekt.
        float mono = (1.0f - vib) * MONO_MIX_GAIN * (dry + wet) + vib * wet;
        if (channels == 1) {
            out[0][n] = level * mono;
        } else {
            float stereo = v[CHORUS_PARAM_OUTPUT];
            float left = (1.0f - vib) * dry + vib * wet; // stereo: lewy czysty (w vibrato też efekt)
            out[0][n] = level * (mono + stereo * (left - mono));
            out[1][n] = level * (mono + stereo * (wet - mono));
        }
    }
}
