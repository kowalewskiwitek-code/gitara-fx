// Test silnika (bez Xcode): sprawdza stabilność i działanie efektu,
// a z argumentem katalogu zapisuje próbki WAV do odsłuchu.
//   cc -O2 -std=c11 -I../DSP dsp_test.c ../DSP/ChorusDSP.c -lm -o dsp_test && ./dsp_test [katalog]
#include "ChorusDSP.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("BŁĄD: " __VA_ARGS__); printf("\n"); } } while (0)

// Prosta „gitara”: akord z syntezy Karplusa-Stronga.
static void make_guitar(float *dst, int frames, double fs) {
    const double notes[] = { 82.41, 123.47, 164.81, 207.65, 246.94, 329.63 }; // akord E-dur
    memset(dst, 0, sizeof(float) * (size_t)frames);
    unsigned seed = 12345;
    for (int k = 0; k < 6; k++) {
        int start = (int)(fs * (0.03 * k)), len = (int)(fs / notes[k]);
        float *ring = calloc((size_t)len, sizeof(float));
        for (int i = 0; i < len; i++) { seed = seed * 1103515245u + 12345u; ring[i] = ((seed >> 16) & 0x7fff) / 16384.0f - 1.0f; }
        int idx = 0;
        for (int n = start; n < frames; n++) {
            int nxt = (idx + 1) % len;
            float s = ring[idx];
            ring[idx] = 0.4985f * (ring[idx] + ring[nxt]);
            idx = nxt;
            dst[n] += 0.12f * s;
        }
        free(ring);
    }
}

static void write_wav(const char *path, const float *l, const float *r, int frames, int fs) {
    FILE *f = fopen(path, "wb");
    if (!f) { printf("Nie mogę zapisać %s\n", path); return; }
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

typedef struct { float p[CHORUS_PARAM_COUNT]; const char *name; } Setting;
//                         LEVEL INPUT MODE  INTENS VRATE VDEPTH OUTPUT
static const Setting kSettings[] = {
    { { 0.80f, 0, 0, 0.40f, 0.40f, 0.50f, 0 }, "chorus" },
    { { 0.80f, 0, 0, 1.00f, 0.40f, 0.50f, 0 }, "chorus-intensity-max" },
    { { 0.80f, 1, 0, 0.40f, 0.40f, 0.50f, 0 }, "chorus-input-high" },
    { { 0.80f, 0, 0, 0.40f, 0.40f, 0.50f, 1 }, "chorus-stereo" },
    { { 0.80f, 0, 1, 0.40f, 0.30f, 0.50f, 0 }, "vibrato" },
    { { 0.80f, 0, 1, 0.40f, 1.00f, 1.00f, 1 }, "vibrato-max" },
    { { 1.00f, 1, 0, 1.00f, 1.00f, 1.00f, 0 }, "ekstremalny" },
};
enum { N_SETTINGS = sizeof kSettings / sizeof kSettings[0] };

// Przetwarza w miejscu blokami o zmiennej długości (jak host).
static void render(double fs, int channels, const Setting *s, const float *src, float *L, float *R, int frames) {
    ChorusDSP *d = chorus_create();
    CHECK(d != NULL, "chorus_create");
    CHECK(chorus_prepare(d, fs, channels) == 0, "chorus_prepare %g", fs);
    for (int p = 0; p < CHORUS_PARAM_COUNT; p++) chorus_set_param(d, p, s->p[p]);
    chorus_reset(d);

    memcpy(L, src, sizeof(float) * (size_t)frames);
    memcpy(R, src, sizeof(float) * (size_t)frames);
    const int blocks[] = { 512, 37, 1024, 1, 256, 4096 };
    for (int pos = 0, b = 0; pos < frames; b++) {
        int len = blocks[b % 6];
        if (pos + len > frames) len = frames - pos;
        float *bufs[2] = { L + pos, R + pos };
        chorus_process(d, (const float *const *)bufs, bufs, channels, len);
        pos += len;
    }
    chorus_destroy(d);
}

static double correlation(const float *a, const float *b, int frames) {
    double ab = 0, aa = 0, bb = 0;
    for (int n = 0; n < frames; n++) { ab += (double)a[n] * b[n]; aa += (double)a[n] * a[n]; bb += (double)b[n] * b[n]; }
    return ab / sqrt(aa * bb + 1e-30);
}

static float peak_of(const float *x, int frames) {
    float p = 0;
    for (int n = 0; n < frames; n++) if (fabsf(x[n]) > p) p = fabsf(x[n]);
    return p;
}

int main(int argc, char **argv) {
    const char *outDir = argc > 1 ? argv[1] : NULL;
    const double rates[] = { 44100, 48000, 96000 };

    for (int r = 0; r < 3; r++) {
        double fs = rates[r];
        int frames = (int)(fs * 6.0);
        float *src = malloc(sizeof(float) * (size_t)frames);
        float *L = malloc(sizeof(float) * (size_t)frames), *R = malloc(sizeof(float) * (size_t)frames);
        make_guitar(src, frames, fs);
        float srcPeak = peak_of(src, frames);

        for (int s = 0; s < N_SETTINGS; s++) {
            const Setting *st = &kSettings[s];
            for (int channels = 1; channels <= 2; channels++) {
                render(fs, channels, st, src, L, R, frames);
                int finite = 1;
                for (int n = 0; n < frames && finite; n++) finite = isfinite(L[n]) && isfinite(R[n]);
                CHECK(finite, "%s @%g/%dch: wartość nieskończona", st->name, fs, channels);
                if (!finite) continue;

                float peak = peak_of(L, frames);
                if (channels == 2 && peak_of(R, frames) > peak) peak = peak_of(R, frames);
                CHECK(peak < 4.0f * srcPeak, "%s @%g/%dch: za głośno (%.3f vs %.3f)", st->name, fs, channels, peak, srcPeak);
                CHECK(peak > 0.25f * srcPeak, "%s @%g/%dch: za cicho (%.3f)", st->name, fs, channels, peak);

                // Efekt musi zmieniać sygnał (na kanale z efektem).
                const float *fx = channels == 2 ? R : L;
                double diff = 0, energy = 0;
                for (int n = 0; n < frames; n++) { double e = fx[n] - src[n]; diff += e * e; energy += (double)src[n] * src[n]; }
                CHECK(diff > 0.01 * energy, "%s @%g/%dch: efekt nie zmienia sygnału", st->name, fs, channels);

                if (channels == 2 && st->p[CHORUS_PARAM_OUTPUT] >= 0.5f && st->p[CHORUS_PARAM_MODE] < 0.5f) {
                    // Stereo chorus: lewy kanał to czysty sygnał po preampie.
                    // (Filtr DC 10 Hz lekko przesuwa fazę najniższej struny, stąd próg 0,98.)
                    double cl = correlation(L, src, frames), cr = correlation(R, src, frames);
                    CHECK(cl > 0.98, "%s @%g: lewy kanał nie jest czysty (korelacja %.4f)", st->name, fs, cl);
                    CHECK(cr < cl - 0.05, "%s @%g: prawy kanał bez efektu (korelacja %.4f)", st->name, fs, cr);
                }
                if (channels == 1 && r == 1)
                    printf("%-22s szczyt %.3f (wejście %.3f), różnica %6.1f dB\n",
                           st->name, peak, srcPeak, 10 * log10(diff / energy));
            }
            if (outDir && fs == 48000) {
                char path[512];
                int stereo = st->p[CHORUS_PARAM_OUTPUT] >= 0.5f;
                render(fs, stereo ? 2 : 1, st, src, L, R, frames);
                snprintf(path, sizeof path, "%s/ce1-%s.wav", outDir, st->name);
                write_wav(path, L, stereo ? R : L, frames, (int)fs);
            }
        }
        if (outDir && fs == 48000) {
            char path[512];
            snprintf(path, sizeof path, "%s/ce1-0-bez-efektu.wav", outDir);
            write_wav(path, src, src, frames, (int)fs);
        }

        // Głośność: LEVEL 0.8 = 0 dB – energia wyjścia mono w rozsądnych granicach wejścia.
        render(fs, 1, &kSettings[0], src, L, R, frames);
        double eo = 0, ei = 0;
        for (int n = 0; n < frames; n++) { eo += (double)L[n] * L[n]; ei += (double)src[n] * src[n]; }
        double gainDb = 10 * log10(eo / ei);
        CHECK(gainDb > -4 && gainDb < 3, "chorus @%g: poziom %.1f dB względem wejścia", fs, gainDb);

        free(src); free(L); free(R);
    }

    // Przełączanie trybów w trakcie grania – bez skoków (trzasków).
    {
        double fs = 48000;
        int frames = 48000 * 2;
        float *src = malloc(sizeof(float) * (size_t)frames), *L = malloc(sizeof(float) * (size_t)frames);
        for (int n = 0; n < frames; n++) src[n] = 0.3f * sinf(2.0f * 3.14159265f * 220.0f * (float)n / (float)fs);
        memcpy(L, src, sizeof(float) * (size_t)frames);
        ChorusDSP *d = chorus_create();
        chorus_prepare(d, fs, 1);
        float maxStep = 0, prev;
        for (int pos = 0; pos < frames; pos += 256) {
            if (pos % 12000 == 0) chorus_set_param(d, CHORUS_PARAM_MODE, (pos / 12000) % 2 ? 1.0f : 0.0f);
            if (pos % 18000 == 0) chorus_set_param(d, CHORUS_PARAM_INPUT, (pos / 18000) % 2 ? 1.0f : 0.0f);
            float *b[1] = { L + pos };
            chorus_process(d, (const float *const *)b, b, 1, 256);
        }
        prev = L[4799];
        for (int n = 4800; n < frames; n++) { float st = fabsf(L[n] - prev); if (st > maxStep) maxStep = st; prev = L[n]; }
        // Sinus 220 Hz o amplitudzie ~0.4 zmienia się maks. o ok. 0.012 na próbkę.
        CHECK(maxStep < 0.05f, "przełączanie trybów: skok %.4f", maxStep);
        chorus_destroy(d); free(src); free(L);
    }

    // Cisza na wejściu → cisza na wyjściu; walidacja parametrów.
    {
        ChorusDSP *d = chorus_create();
        chorus_prepare(d, 48000, 2);
        chorus_set_param(d, CHORUS_PARAM_INPUT, 1.0f);
        static float L[4800], R[4800];
        float *b[2] = { L, R };
        for (int i = 0; i < 200; i++) {
            memset(L, 0, sizeof L); memset(R, 0, sizeof R);
            chorus_process(d, (const float *const *)b, b, 2, 4800);
        }
        CHECK(peak_of(L, 4800) < 1e-6f && peak_of(R, 4800) < 1e-6f, "cisza: szum %g", peak_of(L, 4800));
        chorus_set_param(d, CHORUS_PARAM_INTENSITY, NAN);
        CHECK(chorus_get_param(d, CHORUS_PARAM_INTENSITY) == chorus_default_param(CHORUS_PARAM_INTENSITY), "NaN zmienił parametr");
        chorus_set_param(d, CHORUS_PARAM_VIB_DEPTH, 5.0f);
        CHECK(chorus_get_param(d, CHORUS_PARAM_VIB_DEPTH) == 1.0f, "brak ograniczenia do 0…1");
        chorus_set_param(d, CHORUS_PARAM_MODE, 0.7f);
        CHECK(chorus_get_param(d, CHORUS_PARAM_MODE) == 1.0f, "przełącznik nie jest 0/1");
        chorus_destroy(d);
    }

    if (failures) { printf("%d błędów\n", failures); return 1; }
    printf("Wszystkie testy OK\n");
    return 0;
}
