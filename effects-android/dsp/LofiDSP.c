#include "LofiDSP.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265358979f

// ---- Rozmiary STFT ------------------------------------------------------------------
#define FFT_N    512
#define HOP      256                 // 50% zakładki; okno sinusowe² sumuje się do 1
#define BINS     (FFT_N / 2 + 1)
#define LATENCY  (FFT_N - HOP)       // zapas próbek w FIFO wejścia
#define DRY_DELAY FFT_N              // rzeczywiste opóźnienie toru STFT = LOFI_LATENCY_SAMPLES
#define N_BANDS  20

// ---- Strojenie ------------------------------------------------------------------------
#define MIN_CUTOFF_HZ     2500.0f    // pasmo przy LOSS = 1
#define DROP_BAND_FROM    8          // pasma od tego numeru mogą znikać z ramki
#define PACKET_MAX_PROB   0.33f      // szansa rozpoczęcia utraty na ramkę przy PACKET = 1
#define PACKET_MIN_HOPS   2
#define PACKET_MAX_HOPS   16
#define LEVEL_MIN_DB     -24.0f
#define LEVEL_MAX_DB      6.0f
#define LIMIT_CEILING     0.9f
#define LIMIT_RELEASE_MS  150.0
#define SMOOTH_MS         30.0
#define FILTER_UPDATE     32         // co ile próbek przeliczać filtr
#define REVERB_INPUT_GAIN 0.27f
#define REVERB_FEEDBACK   0.84f
#define REVERB_DAMP       0.3f

static const int kCombLen[4] = { 1116, 1188, 1277, 1356 }; // przy 44,1 kHz (jak Freeverb)
static const int kAllpassLen[2] = { 556, 441 };
#define STEREO_SPREAD 23

// ---- Pomocnicze ---------------------------------------------------------------------

typedef struct { float b0, b1, b2, a1, a2, z1, z2; } Biquad;

static inline float bq_run(Biquad *f, float x) {
    float y = f->b0 * x + f->z1;
    f->z1 = f->b1 * x - f->a1 * y + f->z2;
    f->z2 = f->b2 * x - f->a2 * y;
    return y;
}

static void bq_design(Biquad *f, double fs, double fc, double q, int highpass) {
    double w = 2.0 * 3.14159265358979 * fc / fs, c = cos(w), a = sin(w) / (2.0 * q), a0 = 1 + a;
    if (highpass) {
        f->b0 = (float)((1 + c) / 2 / a0); f->b1 = (float)(-(1 + c) / a0); f->b2 = f->b0;
    } else {
        f->b0 = (float)((1 - c) / 2 / a0); f->b1 = (float)((1 - c) / a0); f->b2 = f->b0;
    }
    f->a1 = (float)(-2 * c / a0); f->a2 = (float)((1 - a) / a0);
}

static inline float flush(float x) { return fabsf(x) < 1e-15f ? 0.0f : x; }

typedef struct { float *buf; int len, idx; float filt; } Comb;
typedef struct { float *buf; int len, idx; } Allpass;

static inline float comb_run(Comb *c, float x) {
    float out = c->buf[c->idx];
    c->filt = flush(out * (1.0f - REVERB_DAMP) + c->filt * REVERB_DAMP);
    c->buf[c->idx] = flush(x + c->filt * REVERB_FEEDBACK);
    if (++c->idx >= c->len) c->idx = 0;
    return out;
}

static inline float allpass_run(Allpass *a, float x) {
    float b = a->buf[a->idx];
    a->buf[a->idx] = flush(x + b * 0.5f);
    if (++a->idx >= a->len) a->idx = 0;
    return b - x;
}

// ---- Stan -----------------------------------------------------------------------------

typedef struct {
    float inFifo[FFT_N], outFifo[FFT_N], outAccum[2 * FFT_N];
    float re[FFT_N], im[FFT_N];
    float lastRe[BINS], lastIm[BINS];         // ostatnia dobra ramka (Repeat)
    float frozenMag[BINS], frozenPhase[BINS]; // FREEZE
    float dryDelay[DRY_DELAY];
    int dryIdx;
    Biquad filter;
    Comb comb[4];
    Allpass allpass[2];
} Channel;

struct LofiDSP {
    _Atomic float target[LOFI_PARAM_COUNT];
    float value[LOFI_PARAM_COUNT];
    float smoothCoef, limitRelease, limitEnv;
    float frameMode, frameFreeze;   // wygładzane co ramkę
    int frozen;                     // widmo przechwycone
    int lossHopsLeft;               // trwająca utrata pakietu
    int filterCounter;
    double fs;
    int channels, rover, bandEdge[N_BANDS + 1];
    unsigned int rng;
    float window[FFT_N], twRe[FFT_N / 2], twIm[FFT_N / 2];
    int bitrev[FFT_N];
    float *reverbMem;
    Channel ch[LOFI_MAX_CHANNELS];
};

static const float kDefaults[LOFI_PARAM_COUNT] = {
    0.50f, // LOSS
    0.0f,  // MODE Standard
    0.0f,  // PACKET
    0.0f,  // PACKET MODE Drop
    0.50f, // FILTER wyłączony
    0.20f, // VERB
    0.0f,  // FREEZE
    1.00f, // MIX – sam efekt
    0.80f  // GAIN 0 dB
};

float lofi_default_param(int index) {
    return (index >= 0 && index < LOFI_PARAM_COUNT) ? kDefaults[index] : 0.0f;
}

static int is_switch(int i) {
    return i == LOFI_PARAM_MODE || i == LOFI_PARAM_PACKET_MODE || i == LOFI_PARAM_FREEZE;
}

static inline float rnd(LofiDSP *d) { // xorshift32 → [0, 1)
    unsigned int x = d->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    d->rng = x;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

// ---- FFT (radix-2, w miejscu) -------------------------------------------------------

static void fft(const LofiDSP *d, float *re, float *im, int inverse) {
    for (int i = 0; i < FFT_N; i++) {
        int j = d->bitrev[i];
        if (j > i) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int size = 2; size <= FFT_N; size <<= 1) {
        int half = size >> 1, step = FFT_N / size;
        for (int start = 0; start < FFT_N; start += size) {
            for (int k = 0; k < half; k++) {
                float wr = d->twRe[k * step], wi = inverse ? -d->twIm[k * step] : d->twIm[k * step];
                int a = start + k, b = a + half;
                float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
        }
    }
}

// ---- Cykl życia -----------------------------------------------------------------------

LofiDSP *lofi_create(unsigned int seed) {
    LofiDSP *d = (LofiDSP *)calloc(1, sizeof(LofiDSP));
    if (!d) return NULL;
    for (int i = 0; i < LOFI_PARAM_COUNT; i++) {
        atomic_init(&d->target[i], kDefaults[i]);
        d->value[i] = kDefaults[i];
    }
    d->rng = seed ? seed : 0x9E3779B9u;

    for (int n = 0; n < FFT_N; n++) d->window[n] = sinf(PI_F * ((float)n + 0.5f) / (float)FFT_N);
    for (int k = 0; k < FFT_N / 2; k++) {
        d->twRe[k] = cosf(2.0f * PI_F * (float)k / (float)FFT_N);
        d->twIm[k] = -sinf(2.0f * PI_F * (float)k / (float)FFT_N);
    }
    int bits = 0;
    while ((1 << bits) < FFT_N) bits++;
    for (int i = 0; i < FFT_N; i++) {
        int r = 0;
        for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        d->bitrev[i] = r;
    }
    // Pasma rozłożone logarytmicznie (jak w kodekach): krawędzie w numerach binów 1 … 256.
    d->bandEdge[0] = 1;
    for (int b = 1; b <= N_BANDS; b++) {
        int e = (int)lrint(pow((double)(BINS - 1), (double)b / N_BANDS));
        if (e <= d->bandEdge[b - 1]) e = d->bandEdge[b - 1] + 1;
        d->bandEdge[b] = e;
    }
    d->bandEdge[N_BANDS] = BINS;
    return d;
}

void lofi_destroy(LofiDSP *d) {
    if (!d) return;
    free(d->reverbMem);
    free(d);
}

int lofi_prepare(LofiDSP *d, double fs, int channels) {
    if (!d || fs <= 0.0 || channels < 1) return -1;
    if (channels > LOFI_MAX_CHANNELS) channels = LOFI_MAX_CHANNELS;

    double scale = fs / 44100.0;
    size_t total = 0;
    int lens[LOFI_MAX_CHANNELS][6];
    for (int c = 0; c < channels; c++) {
        for (int i = 0; i < 4; i++) { lens[c][i] = (int)((kCombLen[i] + c * STEREO_SPREAD) * scale) + 1; total += (size_t)lens[c][i]; }
        for (int i = 0; i < 2; i++) { lens[c][4 + i] = (int)((kAllpassLen[i] + c * STEREO_SPREAD) * scale) + 1; total += (size_t)lens[c][4 + i]; }
    }
    float *mem = (float *)calloc(total, sizeof(float));
    if (!mem) return -1;
    free(d->reverbMem);
    d->reverbMem = mem;

    float *p = mem;
    for (int c = 0; c < channels; c++) {
        Channel *ch = &d->ch[c];
        for (int i = 0; i < 4; i++) { ch->comb[i].buf = p; ch->comb[i].len = lens[c][i]; p += lens[c][i]; }
        for (int i = 0; i < 2; i++) { ch->allpass[i].buf = p; ch->allpass[i].len = lens[c][4 + i]; p += lens[c][4 + i]; }
    }
    d->fs = fs;
    d->channels = channels;
    d->smoothCoef = (float)exp(-1.0 / (SMOOTH_MS * 0.001 * fs));
    d->limitRelease = (float)exp(-1.0 / (LIMIT_RELEASE_MS * 0.001 * fs));
    lofi_reset(d);
    return 0;
}

void lofi_reset(LofiDSP *d) {
    if (!d) return;
    for (int c = 0; c < d->channels; c++) {
        Channel *ch = &d->ch[c];
        memset(ch->inFifo, 0, sizeof ch->inFifo);
        memset(ch->outFifo, 0, sizeof ch->outFifo);
        memset(ch->outAccum, 0, sizeof ch->outAccum);
        memset(ch->lastRe, 0, sizeof ch->lastRe);
        memset(ch->lastIm, 0, sizeof ch->lastIm);
        memset(ch->frozenMag, 0, sizeof ch->frozenMag);
        memset(ch->frozenPhase, 0, sizeof ch->frozenPhase);
        memset(ch->dryDelay, 0, sizeof ch->dryDelay);
        ch->dryIdx = 0;
        ch->filter.z1 = ch->filter.z2 = 0.0f;
        for (int i = 0; i < 4; i++) { if (ch->comb[i].buf) memset(ch->comb[i].buf, 0, sizeof(float) * (size_t)ch->comb[i].len); ch->comb[i].idx = 0; ch->comb[i].filt = 0; }
        for (int i = 0; i < 2; i++) { if (ch->allpass[i].buf) memset(ch->allpass[i].buf, 0, sizeof(float) * (size_t)ch->allpass[i].len); ch->allpass[i].idx = 0; }
    }
    d->rover = LATENCY;
    d->lossHopsLeft = 0;
    d->frozen = 0;
    d->limitEnv = 0.0f;
    d->filterCounter = 0;
    for (int i = 0; i < LOFI_PARAM_COUNT; i++)
        d->value[i] = atomic_load_explicit(&d->target[i], memory_order_relaxed);
    d->frameMode = d->value[LOFI_PARAM_MODE];
    d->frameFreeze = d->value[LOFI_PARAM_FREEZE];
}

void lofi_set_param(LofiDSP *d, int index, float v) {
    if (!d || index < 0 || index >= LOFI_PARAM_COUNT || !(v == v)) return;
    v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    if (is_switch(index)) v = v >= 0.5f ? 1.0f : 0.0f;
    atomic_store_explicit(&d->target[index], v, memory_order_relaxed);
}

float lofi_get_param(const LofiDSP *d, int index) {
    if (!d || index < 0 || index >= LOFI_PARAM_COUNT) return 0.0f;
    return atomic_load_explicit((_Atomic float *)&d->target[index], memory_order_relaxed);
}

// ---- Ramka widmowa -------------------------------------------------------------------

static void process_frame(LofiDSP *d, const float *tgt) {
    const float loss = d->value[LOFI_PARAM_LOSS];
    d->frameMode += 0.3f * (tgt[LOFI_PARAM_MODE] - d->frameMode);
    d->frameFreeze += 0.25f * (tgt[LOFI_PARAM_FREEZE] - d->frameFreeze);
    const float inverse = d->frameMode, freeze = d->frameFreeze;

    // Decyzje losowe wspólne dla kanałów: wycięte pasma i utrata pakietu.
    int dropBand[N_BANDS] = {0};
    float dropProb = 0.35f * loss * sqrtf(loss);
    for (int b = DROP_BAND_FROM; b < N_BANDS; b++) dropBand[b] = rnd(d) < dropProb;

    int lost = 0;
    if (d->lossHopsLeft > 0) {
        d->lossHopsLeft--;
        lost = 1;
    } else {
        float p = d->value[LOFI_PARAM_PACKET];
        if (p > 0.0f && rnd(d) < PACKET_MAX_PROB * p * p) {
            d->lossHopsLeft = PACKET_MIN_HOPS + (int)(rnd(d) * (PACKET_MAX_HOPS - PACKET_MIN_HOPS + 1)) - 1;
            lost = 1;
        }
    }
    const int repeat = d->value[LOFI_PARAM_PACKET_MODE] >= 0.5f;

    const float nyq = (float)d->fs * 0.5f;
    const float cutoff = nyq * powf(MIN_CUTOFF_HZ / nyq, loss);
    const int cutBin = (int)(cutoff / nyq * (float)(BINS - 1));
    const int quantize = loss > 1e-4f;
    const float bits = 10.0f - 9.0f * loss;
    const float stepScale = powf(2.0f, -bits);
    const float threshold = 0.6f * loss * loss;
    const int capture = tgt[LOFI_PARAM_FREEZE] >= 0.5f && !d->frozen; // przechwyt od razu po włączeniu
    if (tgt[LOFI_PARAM_FREEZE] < 0.5f && freeze < 0.02f) d->frozen = 0;

    for (int c = 0; c < d->channels; c++) {
        Channel *ch = &d->ch[c];
        float *re = ch->re, *im = ch->im;
        for (int n = 0; n < FFT_N; n++) { re[n] = ch->inFifo[n] * d->window[n]; im[n] = 0.0f; }
        fft(d, re, im, 0);

        // Degradacja „kodeka” na połowie widma (biny 1 … N/2). Bin 0 (najniższe częstotliwości
        // ramki) zostaje bez zmian – w trybie Inverse nic z niego nie „wyrzucono”.
        re[0] *= 1.0f - inverse;
        im[0] = 0.0f;
        for (int b = 0; b < N_BANDS; b++) {
            int lo = d->bandEdge[b], hi = d->bandEdge[b + 1];
            float maxMag = 0.0f;
            if (quantize) {
                for (int k = lo; k < hi; k++) {
                    float m = sqrtf(re[k] * re[k] + im[k] * im[k]);
                    if (m > maxMag) maxMag = m;
                }
            }
            float step = maxMag * stepScale, floorMag = maxMag * threshold;
            for (int k = lo; k < hi; k++) {
                float xr = re[k], xi = im[k], dr = xr, di = xi;
                if (k > cutBin || dropBand[b]) {
                    dr = di = 0.0f;
                } else if (quantize && step > 0.0f) {
                    float m = sqrtf(xr * xr + xi * xi);
                    float mq = m < floorMag ? 0.0f : step * floorf(m / step + 0.5f);
                    float g = m > 1e-20f ? mq / m : 0.0f;
                    dr = xr * g; di = xi * g;
                }
                // Standard: to, co zostało; Inverse: to, co wyrzucono.
                re[k] = dr + inverse * (xr - 2.0f * dr);
                im[k] = di + inverse * (xi - 2.0f * di);
            }
        }

        // Utrata pakietu: cisza albo powtórzenie ostatniej dobrej ramki.
        if (lost) {
            for (int k = 0; k < BINS; k++) {
                re[k] = repeat ? ch->lastRe[k] : 0.0f;
                im[k] = repeat ? ch->lastIm[k] : 0.0f;
            }
        } else {
            memcpy(ch->lastRe, re, sizeof(float) * BINS);
            memcpy(ch->lastIm, im, sizeof(float) * BINS);
        }

        // FREEZE: zatrzymane widmo z fazą biegnącą dalej (z lekkim „rozmyciem”).
        if (capture) {
            for (int k = 0; k < BINS; k++) {
                ch->frozenMag[k] = sqrtf(re[k] * re[k] + im[k] * im[k]);
                ch->frozenPhase[k] = atan2f(im[k], re[k]);
            }
        }
        if (freeze > 0.001f && (d->frozen || capture)) {
            for (int k = 1; k < BINS; k++) {
                float ph = ch->frozenPhase[k] + PI_F * (float)k + (rnd(d) - 0.5f) * 0.6f;
                ph -= 2.0f * PI_F * floorf(ph / (2.0f * PI_F));
                ch->frozenPhase[k] = ph;
                float fr = ch->frozenMag[k] * cosf(ph), fi = ch->frozenMag[k] * sinf(ph);
                re[k] += freeze * (fr - re[k]);
                im[k] += freeze * (fi - im[k]);
            }
        }

        // Symetria widma sygnału rzeczywistego, odwrotna FFT, okno i nakładanie.
        im[0] = 0.0f; im[FFT_N / 2] = 0.0f;
        for (int k = 1; k < FFT_N / 2; k++) { re[FFT_N - k] = re[k]; im[FFT_N - k] = -im[k]; }
        fft(d, re, im, 1);
        const float scale = 1.0f / (float)FFT_N;
        for (int n = 0; n < FFT_N; n++) ch->outAccum[n] += re[n] * scale * d->window[n];
        memcpy(ch->outFifo, ch->outAccum, sizeof(float) * HOP);
        memmove(ch->outAccum, ch->outAccum + HOP, sizeof(float) * FFT_N);
        memset(ch->outAccum + FFT_N, 0, sizeof(float) * HOP);
        memmove(ch->inFifo, ch->inFifo + HOP, sizeof(float) * LATENCY);
    }
    if (capture) d->frozen = 1;
}

// ---- Przetwarzanie --------------------------------------------------------------------

static void update_filter(LofiDSP *d) {
    float f = d->value[LOFI_PARAM_FILTER], off = fabsf(f - 0.5f);
    float amount = (off - 0.03f) / 0.47f;
    if (amount < 0.0f) amount = 0.0f; else if (amount > 1.0f) amount = 1.0f;
    int highpass = f > 0.5f;
    double fc = highpass ? 30.0 * pow(5000.0 / 30.0, amount) : 18000.0 * pow(250.0 / 18000.0, amount);
    double maxFc = d->fs * 0.45;
    if (fc > maxFc) fc = maxFc;
    for (int c = 0; c < d->channels; c++) bq_design(&d->ch[c].filter, d->fs, fc, 0.9, highpass);
}

void lofi_process(LofiDSP *d, const float *const *in, float *const *out, int channels, int frames) {
    if (!d || !d->reverbMem || frames <= 0) return;
    if (channels > d->channels) channels = d->channels;
    if (channels < 1) return;

    float tgt[LOFI_PARAM_COUNT];
    for (int p = 0; p < LOFI_PARAM_COUNT; p++)
        tgt[p] = atomic_load_explicit(&d->target[p], memory_order_relaxed);
    const float sm = d->smoothCoef;
    float *v = d->value;

    for (int n = 0; n < frames; n++) {
        for (int p = 0; p < LOFI_PARAM_COUNT; p++) v[p] = tgt[p] + sm * (v[p] - tgt[p]);
        if (d->filterCounter-- <= 0) { update_filter(d); d->filterCounter = FILTER_UPDATE; }

        float filterOff = fabsf(v[LOFI_PARAM_FILTER] - 0.5f);
        float filterMix = (filterOff - 0.01f) / 0.02f;
        if (filterMix < 0.0f) filterMix = 0.0f; else if (filterMix > 1.0f) filterMix = 1.0f;
        float verb = v[LOFI_PARAM_VERB], mix = v[LOFI_PARAM_MIX];
        float gain = powf(10.0f, (LEVEL_MIN_DB + (LEVEL_MAX_DB - LEVEL_MIN_DB) * v[LOFI_PARAM_GAIN]) / 20.0f);

        int pos = d->rover;
        float y[LOFI_MAX_CHANNELS], peak = 0.0f;
        for (int c = 0; c < channels; c++) {
            Channel *ch = &d->ch[c];
            float x = in[c][n];
            ch->inFifo[pos] = x;
            float s = ch->outFifo[pos - LATENCY];

            float filtered = bq_run(&ch->filter, s);
            s += filterMix * (filtered - s);

            float r = 0.0f, rin = s * REVERB_INPUT_GAIN;
            for (int i = 0; i < 4; i++) r += comb_run(&ch->comb[i], rin);
            for (int i = 0; i < 2; i++) r = allpass_run(&ch->allpass[i], r);
            s = s * (1.0f - 0.5f * verb) + r * verb;

            float dry = ch->dryDelay[ch->dryIdx];
            ch->dryDelay[ch->dryIdx] = x;
            if (++ch->dryIdx >= DRY_DELAY) ch->dryIdx = 0;

            y[c] = gain * (dry + mix * (s - dry));
            if (fabsf(y[c]) > peak) peak = fabsf(y[c]);
        }
        // Limiter wspólny dla kanałów: natychmiastowy atak, łagodne puszczanie.
        d->limitEnv = peak > d->limitEnv ? peak : peak + d->limitRelease * (d->limitEnv - peak);
        float g = d->limitEnv > LIMIT_CEILING ? LIMIT_CEILING / d->limitEnv : 1.0f;
        for (int c = 0; c < channels; c++) out[c][n] = y[c] * g;

        if (++d->rover >= FFT_N) {
            d->rover = LATENCY;
            process_frame(d, tgt);
        }
    }
}
