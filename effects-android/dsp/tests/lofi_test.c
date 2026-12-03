// Test efektu lo-fi (bez Androida): poprawność STFT, tryby, pakiety, freeze, limiter, stabilność.
// Z argumentem katalogu zapisuje próbki WAV do odsłuchu.
//   cc -O2 -std=c11 -I.. lofi_test.c ../LofiDSP.c -lm -o lofi_test && ./lofi_test [katalog]
#include "LofiDSP.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("BŁĄD: " __VA_ARGS__); printf("\n"); } } while (0)
#define LAT LOFI_LATENCY_SAMPLES

static void make_guitar(float *dst, int frames, double fs) {
    const double notes[] = { 82.41, 123.47, 164.81, 207.65, 246.94, 329.63 };
    memset(dst, 0, sizeof(float) * (size_t)frames);
    unsigned seed = 12345;
    for (int rep = 0; rep < 3; rep++) { // trzy uderzenia akordu
        int base = (int)(fs * 2.0 * rep);
        for (int k = 0; k < 6; k++) {
            int start = base + (int)(fs * (0.02 * k)), len = (int)(fs / notes[k]);
            float *ring = calloc((size_t)len, sizeof(float));
            for (int i = 0; i < len; i++) { seed = seed * 1103515245u + 12345u; ring[i] = ((seed >> 16) & 0x7fff) / 16384.0f - 1.0f; }
            int idx = 0;
            for (int n = start; n < frames && n < base + (int)(fs * 2.0); n++) {
                int nxt = (idx + 1) % len;
                float s = ring[idx];
                ring[idx] = 0.4985f * (ring[idx] + ring[nxt]);
                idx = nxt;
                dst[n] += 0.12f * s;
            }
            free(ring);
        }
    }
}

static void write_wav(const char *path, const float *l, const float *r, int frames, int fs) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    uint32_t data = (uint32_t)frames * 4, riff = 36 + data, fmtLen = 16, rate = (uint32_t)fs, byteRate = rate * 4;
    uint16_t pcm = 1, ch = 2, align = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmtLen, 4, 1, f); fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f);
    fwrite(&byteRate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    for (int n = 0; n < frames; n++) {
        float s[2]; s[0] = l[n]; s[1] = r[n];
        for (int c = 0; c < 2; c++) {
            float v = s[c] > 1 ? 1 : (s[c] < -1 ? -1 : s[c]);
            int16_t q = (int16_t)lrintf(v * 32767.0f);
            fwrite(&q, 2, 1, f);
        }
    }
    fclose(f);
}

//                    LOSS MODE PACKET PMODE FILTER VERB FREEZE MIX  GAIN
typedef struct { float p[LOFI_PARAM_COUNT]; const char *name; } Setting;
static const Setting kClean   = { { 0.0f, 0, 0.0f, 0, 0.5f, 0.0f, 0, 1.0f, 0.8f }, "przezroczysty" };
static const Setting kDemos[] = {
    { { 0.45f, 0, 0.0f, 0, 0.5f, 0.15f, 0, 1.0f, 0.8f }, "lossy-srednio" },
    { { 0.85f, 0, 0.0f, 0, 0.5f, 0.15f, 0, 1.0f, 0.8f }, "lossy-mocno" },
    { { 0.60f, 1, 0.0f, 0, 0.5f, 0.15f, 0, 1.0f, 0.8f }, "inverse" },
    { { 0.50f, 0, 0.60f, 0, 0.5f, 0.10f, 0, 1.0f, 0.8f }, "pakiety-drop" },
    { { 0.50f, 0, 0.60f, 1, 0.5f, 0.10f, 0, 1.0f, 0.8f }, "pakiety-repeat" },
    { { 0.60f, 0, 0.0f, 0, 0.15f, 0.45f, 0, 1.0f, 0.8f }, "filtr-lp-pogłos" },
    { { 0.70f, 0, 0.30f, 1, 0.80f, 0.30f, 0, 0.7f, 0.8f }, "filtr-hp-mix" },
    { { 1.00f, 1, 1.00f, 1, 0.90f, 1.00f, 0, 1.0f, 1.0f }, "ekstremalny" },
};
enum { N_DEMOS = sizeof kDemos / sizeof kDemos[0] };

static LofiDSP *make(double fs, int channels, const Setting *s, unsigned seed) {
    LofiDSP *d = lofi_create(seed);
    CHECK(d && lofi_prepare(d, fs, channels) == 0, "lofi_prepare %g", fs);
    for (int p = 0; p < LOFI_PARAM_COUNT; p++) lofi_set_param(d, p, s->p[p]);
    lofi_reset(d);
    return d;
}

static void run(LofiDSP *d, int channels, float *L, float *R, int frames) {
    const int blocks[] = { 512, 37, 1024, 1, 256, 4096, 192 };
    for (int pos = 0, b = 0; pos < frames; b++) {
        int len = blocks[b % 7];
        if (pos + len > frames) len = frames - pos;
        float *bufs[2] = { L + pos, R + pos };
        lofi_process(d, (const float *const *)bufs, bufs, channels, len);
        pos += len;
    }
}

static void render(double fs, int channels, const Setting *s, const float *src, float *L, float *R, int frames) {
    LofiDSP *d = make(fs, channels, s, 777);
    memcpy(L, src, sizeof(float) * (size_t)frames);
    memcpy(R, src, sizeof(float) * (size_t)frames);
    run(d, channels, L, R, frames);
    lofi_destroy(d);
}

static double err_vs_delayed(const float *out, const float *src, int frames, double *energy) {
    double e = 0, en = 0;
    for (int n = LAT; n < frames; n++) { double x = src[n - LAT]; e += (out[n] - x) * (out[n] - x); en += x * x; }
    if (energy) *energy = en;
    return e / (en + 1e-30);
}

// Energia powyżej f [Hz] liczona prostym filtrem różnicowym 4. rzędu (szacunek).
static double hf_energy(const float *x, int frames) {
    double e = 0;
    for (int n = 4; n < frames; n++) {
        double d4 = x[n] - 4 * x[n - 1] + 6 * x[n - 2] - 4 * x[n - 3] + x[n - 4];
        e += d4 * d4;
    }
    return e;
}

int main(int argc, char **argv) {
    const char *outDir = argc > 1 ? argv[1] : NULL;
    const double rates[] = { 44100, 48000, 96000 };

    for (int r = 0; r < 3; r++) {
        double fs = rates[r];
        int frames = (int)(fs * 6.0);
        float *src = malloc(sizeof(float) * (size_t)frames), *L = malloc(sizeof(float) * (size_t)frames),
              *R = malloc(sizeof(float) * (size_t)frames), *L2 = malloc(sizeof(float) * (size_t)frames),
              *R2 = malloc(sizeof(float) * (size_t)frames);
        make_guitar(src, frames, fs);

        // 1. Bez degradacji STFT odtwarza sygnał (opóźniony o 256 próbek).
        for (int channels = 1; channels <= 2; channels++) {
            render(fs, channels, &kClean, src, L, R, frames);
            double rel = err_vs_delayed(L, src, frames, NULL);
            CHECK(rel < 1e-6, "przezroczystość @%g/%dch: błąd %.2e", fs, channels, rel);
            if (channels == 2) CHECK(err_vs_delayed(R, src, frames, NULL) < 1e-6, "przezroczystość prawy @%g", fs);
        }
        // 2. MIX = 0 → sam sygnał czysty, również przy pełnym efekcie.
        {
            Setting s = kDemos[N_DEMOS - 1]; s.p[LOFI_PARAM_MIX] = 0.0f; s.p[LOFI_PARAM_GAIN] = 0.8f;
            render(fs, 1, &s, src, L, R, frames);
            CHECK(err_vs_delayed(L, src, frames, NULL) < 1e-6, "MIX=0 @%g: sygnał nie jest czysty", fs);
        }
        // 3. Standard + Inverse = oryginał (tryb Inverse to dokładnie „to, co wyrzucono”).
        {
            Setting a = { { 0.7f, 0, 0, 0, 0.5f, 0, 0, 1, 0.8f }, "std" }, b = a;
            b.p[LOFI_PARAM_MODE] = 1;
            render(fs, 1, &a, src, L, R, frames);
            render(fs, 1, &b, src, L2, R2, frames);
            for (int n = 0; n < frames; n++) L2[n] += L[n];
            double rel = err_vs_delayed(L2, src, frames, NULL);
            CHECK(rel < 1e-5, "Standard + Inverse @%g: błąd %.2e", fs, rel);
            double e = 0, en;
            err_vs_delayed(L, src, frames, &en);
            for (int n = 0; n < frames; n++) e += (double)(L2[n] - L[n]) * (L2[n] - L[n]);
            CHECK(e > 0.01 * en, "Inverse @%g: prawie cisza – degradacja nic nie robi?", fs);
        }
        // 4. Większy LOSS → mniej wysokich częstotliwości.
        {
            Setting lo = { { 0.1f, 0, 0, 0, 0.5f, 0, 0, 1, 0.8f }, "lo" }, hi = lo;
            hi.p[LOFI_PARAM_LOSS] = 1.0f;
            render(fs, 1, &lo, src, L, R, frames);
            render(fs, 1, &hi, src, L2, R2, frames);
            double a = hf_energy(L, frames), b = hf_energy(L2, frames);
            CHECK(b < 0.2 * a, "LOSS @%g: wysokie nie spadły (%.3g → %.3g)", fs, a, b);
            if (r == 1) printf("wysokie tony LOSS 0.1 → 1.0: %.1f dB\n", 10 * log10(b / a));
        }
        // 5. Pakiety (Drop): część ramek to cisza; bez pakietów – brak dziur.
        {
            Setting s = { { 0.0f, 0, 0.8f, 0, 0.5f, 0, 0, 1, 0.8f }, "drop" };
            float *tone = malloc(sizeof(float) * (size_t)frames);
            for (int n = 0; n < frames; n++) tone[n] = 0.3f * sinf(2.0f * 3.14159265f * 440.0f * (float)n / (float)fs);
            for (int pass = 0; pass < 2; pass++) {
                if (pass == 1) s.p[LOFI_PARAM_PACKET] = 0.0f;
                render(fs, 1, &s, tone, L, R, frames);
                int win = 256, quiet = 0, total = 0;
                for (int n = (int)fs / 2; n + win < frames; n += win, total++) {
                    float m = 0;
                    for (int k = 0; k < win; k++) if (fabsf(L[n + k]) > m) m = fabsf(L[n + k]);
                    if (m < 0.01f) quiet++;
                }
                double frac = (double)quiet / total;
                if (pass == 0) {
                    CHECK(frac > 0.1 && frac < 0.8, "pakiety @%g: udział ciszy %.2f", fs, frac);
                    if (r == 1) printf("pakiety (PACKET 0.8, Drop): cisza w %.0f%% okien\n", 100 * frac);
                } else {
                    CHECK(quiet == 0, "PACKET=0 @%g: %d dziur", fs, quiet);
                }
            }
            free(tone);
        }
        // 6. FREEZE: po wyciszeniu wejścia dźwięk trwa dalej.
        {
            Setting s = { { 0.3f, 0, 0, 0, 0.5f, 0, 0, 1, 0.8f }, "freeze" };
            LofiDSP *d = make(fs, 1, &s, 99);
            int n1 = (int)fs; // 1 s gry, potem freeze i cisza
            for (int n = 0; n < frames; n++) L[n] = n < n1 + (int)(fs * 0.1) ? src[n] : 0.0f;
            float *b[2] = { L, R };
            lofi_process(d, (const float *const *)b, b, 1, n1);
            lofi_set_param(d, LOFI_PARAM_FREEZE, 1.0f);
            b[0] = L + n1; b[1] = R + n1;
            lofi_process(d, (const float *const *)b, b, 1, frames - n1);
            double e = 0;
            int s0 = n1 + (int)fs, s1 = n1 + 2 * (int)fs; // sekunda ciszy na wejściu
            for (int n = s0; n < s1; n++) e += (double)L[n] * L[n];
            double rms = sqrt(e / (s1 - s0));
            CHECK(rms > 0.003, "FREEZE @%g: brak zamrożonego dźwięku (RMS %.4f)", fs, rms);
            // Wyłączenie FREEZE → cichnie.
            lofi_set_param(d, LOFI_PARAM_FREEZE, 0.0f);
            memset(L, 0, sizeof(float) * (size_t)fs);
            b[0] = L; b[1] = R;
            lofi_process(d, (const float *const *)b, b, 1, (int)fs);
            float m = 0;
            for (int n = (int)fs / 2; n < (int)fs; n++) if (fabsf(L[n]) > m) m = fabsf(L[n]);
            CHECK(m < 1e-4f, "FREEZE wyłączony @%g: nadal gra (%.4f)", fs, m);
            lofi_destroy(d);
        }
        // 7. Wszystkie ustawienia: skończone wartości, sensowna głośność, limiter.
        for (int s = 0; s < N_DEMOS; s++) {
            for (int channels = 1; channels <= 2; channels++) {
                render(fs, channels, &kDemos[s], src, L, R, frames);
                float m = 0;
                int ok = 1;
                for (int n = 0; n < frames && ok; n++) {
                    ok = isfinite(L[n]) && isfinite(R[n]);
                    if (fabsf(L[n]) > m) m = fabsf(L[n]);
                    if (channels == 2 && fabsf(R[n]) > m) m = fabsf(R[n]);
                }
                CHECK(ok, "%s @%g/%dch: wartość nieskończona", kDemos[s].name, fs, channels);
                CHECK(m <= 0.9001f, "%s @%g/%dch: limiter przepuścił %.3f", kDemos[s].name, fs, channels, m);
                CHECK(m > 0.01f, "%s @%g/%dch: cisza", kDemos[s].name, fs, channels);
            }
            if (outDir && fs == 48000) {
                char path[512];
                render(fs, 2, &kDemos[s], src, L, R, frames);
                snprintf(path, sizeof path, "%s/lofi-%d-%s.wav", outDir, s + 1, kDemos[s].name);
                write_wav(path, L, R, frames, (int)fs);
            }
        }
        if (outDir && fs == 48000) {
            char path[512];
            snprintf(path, sizeof path, "%s/lofi-0-bez-efektu.wav", outDir);
            write_wav(path, src, src, frames, (int)fs);
        }
        free(src); free(L); free(R); free(L2); free(R2);
    }

    // 8. Cisza → cisza (także z pogłosem i stratami) i walidacja parametrów.
    {
        Setting s = kDemos[N_DEMOS - 1];
        s.p[LOFI_PARAM_FREEZE] = 0;
        LofiDSP *d = make(48000, 2, &s, 5);
        static float L[4800], R[4800];
        float *b[2] = { L, R };
        for (int i = 0; i < 100; i++) {
            memset(L, 0, sizeof L); memset(R, 0, sizeof R);
            lofi_process(d, (const float *const *)b, b, 2, 4800);
        }
        float m = 0;
        for (int n = 0; n < 4800; n++) { if (fabsf(L[n]) > m) m = fabsf(L[n]); if (fabsf(R[n]) > m) m = fabsf(R[n]); }
        CHECK(m == 0.0f, "cisza: szum %g", m);
        lofi_set_param(d, LOFI_PARAM_LOSS, NAN);
        CHECK(lofi_get_param(d, LOFI_PARAM_LOSS) == 1.0f, "NaN zmienił parametr");
        lofi_set_param(d, LOFI_PARAM_VERB, -3.0f);
        CHECK(lofi_get_param(d, LOFI_PARAM_VERB) == 0.0f, "brak ograniczenia do 0…1");
        lofi_set_param(d, LOFI_PARAM_FREEZE, 0.6f);
        CHECK(lofi_get_param(d, LOFI_PARAM_FREEZE) == 1.0f, "przełącznik nie jest 0/1");
        lofi_destroy(d);
    }

    if (failures) { printf("%d błędów\n", failures); return 1; }
    printf("Wszystkie testy OK\n");
    return 0;
}
