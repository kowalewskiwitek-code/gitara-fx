// Test toru efektów i nagrywania z aplikacji na Androida (bez Oboe). Budowanie: patrz README w effects-android.
#include "FxChain.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; std::printf("BŁĄD: " __VA_ARGS__); std::printf("\n"); } } while (0)

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "/tmp";
    const int fs = 48000;
    FxChain chain;
    CHECK(chain.prepare(fs), "prepare");

    std::vector<float> in(fs * 4), out(fs * 4 * 2);
    for (int n = 0; n < fs * 4; n++) in[n] = 0.25f * std::sin(2.0f * 3.14159265f * 196.0f * n / fs) * std::exp(-(float)(n % fs) / fs * 2.0f);

    // 1. Oba efekty wyłączone → wyjście = wejście (stereo), wzmocnienie 0 dB.
    chain.setParam(FX_GLOBAL, GLOBAL_ENSEMBLE_ON, 0);
    chain.setParam(FX_GLOBAL, GLOBAL_LOFI_ON, 0);
    chain.prepare(fs);
    chain.process(in.data(), fs, out.data(), 2, fs);
    double err = 0;
    for (int n = 0; n < fs; n++) err = std::fmax(err, std::fabs(out[2 * n] - in[n]) + std::fabs(out[2 * n + 1] - in[n]));
    CHECK(err < 1e-5, "bypass: błąd %g", err);

    // 2. Wejście krótsze niż wyjście → reszta to cisza, a nie śmieci; wyjście mono.
    std::vector<float> mono(1000, 7.0f);
    chain.process(in.data(), 600, mono.data(), 1, 1000);
    bool tailQuiet = true;
    for (int n = 700; n < 1000; n++) tailQuiet &= std::fabs(mono[n]) < 1e-6f;
    CHECK(tailQuiet, "brak wejścia → oczekiwana cisza");

    // 3. Włączenie efektów w trakcie: bez skoków > 0.1 między próbkami; nagrywanie do WAV.
    char path[512];
    std::snprintf(path, sizeof path, "%s/gitarafx-test.wav", dir);
    CHECK(chain.recorder().start(path, fs), "start nagrywania");
    float prevL = out[2 * (fs - 1)], maxStep = 0, peak = 0;
    for (int blk = 0; blk < fs * 3 / 240; blk++) {
        if (blk == 100) chain.setParam(FX_GLOBAL, GLOBAL_ENSEMBLE_ON, 1);
        if (blk == 200) { chain.setParam(FX_GLOBAL, GLOBAL_LOFI_ON, 1); chain.setParam(FX_LOFI, LOFI_PARAM_PACKET, 0.5f); }
        if (blk == 400) chain.setParam(FX_GLOBAL, GLOBAL_INPUT_GAIN, 1.0f); // +24 dB → bezpiecznik
        float *o = out.data();
        chain.process(in.data() + fs + blk * 240, 240, o, 2, 240);
        for (int i = 0; i < 240; i++) {
            if (blk < 400) maxStep = std::fmax(maxStep, std::fabs(o[2 * i] - prevL));
            prevL = o[2 * i];
            peak = std::fmax(peak, std::fabs(o[2 * i]));
            CHECK(std::isfinite(o[2 * i]) && std::isfinite(o[2 * i + 1]), "nieskończona wartość");
        }
    }
    CHECK(maxStep < 0.1f, "przełączanie: skok %.3f", maxStep);
    CHECK(peak <= 1.0f, "bezpiecznik: %.3f", peak);
    CHECK(chain.recorder().stop(), "stop nagrywania");

    // Plik WAV: nagłówek i długość ≈ 3 s.
    FILE *f = std::fopen(path, "rb");
    CHECK(f != nullptr, "brak pliku");
    if (f) {
        unsigned char h[44];
        size_t got = std::fread(h, 1, 44, f);
        std::fseek(f, 0, SEEK_END);
        long size = std::ftell(f);
        std::fclose(f);
        unsigned dataBytes = h[40] | (h[41] << 8) | (h[42] << 16) | ((unsigned)h[43] << 24);
        CHECK(got == 44 && std::memcmp(h, "RIFF", 4) == 0 && std::memcmp(h + 8, "WAVE", 4) == 0, "zły nagłówek");
        CHECK((long)dataBytes + 44 == size, "rozmiar danych %u vs plik %ld", dataBytes, size);
        double secs = dataBytes / 4.0 / fs;
        CHECK(std::fabs(secs - 3.0) < 0.01, "długość nagrania %.3f s", secs);
        std::printf("nagranie: %.2f s, %ld bajtów\n", secs, size);
    }
    CHECK(chain.takeInputPeak() > 0.1f, "brak wskaźnika wejścia");

    if (failures) { std::printf("%d błędów\n", failures); return 1; }
    std::printf("Wszystkie testy OK\n");
    return 0;
}
