// Scenariusz testu zgodności (wspólny dla wersji natywnej; test w Node odtwarza go w JS –
// zmiany tutaj trzeba powtórzyć w wasm_test.mjs).
#ifndef SCENARIO_H
#define SCENARIO_H

#define SCENARIO_RATE 48000
#define SCENARIO_SECONDS 6
#define SCENARIO_BLOCK 128

typedef void (*SetFn)(int effect, int index, float value);

// Akord gitarowy (Karplus-Strong), uderzany co 1,5 s.
static void scenario_input(float *dst, int frames) {
    const double notes[] = { 82.41, 123.47, 164.81, 207.65, 246.94, 329.63 };
    unsigned seed = 12345;
    for (int n = 0; n < frames; n++) dst[n] = 0.0f;
    for (int hit = 0; hit < 4; hit++) {
        int base = (int)(SCENARIO_RATE * 1.5 * hit);
        for (int k = 0; k < 6; k++) {
            int start = base + (int)(SCENARIO_RATE * 0.02 * k), len = (int)(SCENARIO_RATE / notes[k]);
            float ring[600];
            for (int i = 0; i < len; i++) { seed = seed * 1103515245u + 12345u; ring[i] = ((seed >> 16) & 0x7fff) / 16384.0f - 1.0f; }
            int idx = 0;
            for (int n = start; n < frames && n < base + (int)(SCENARIO_RATE * 1.5); n++) {
                int nxt = (idx + 1) % len;
                float s = ring[idx];
                ring[idx] = 0.4985f * (ring[idx] + ring[nxt]);
                idx = nxt;
                dst[n] += 0.12f * s;
            }
        }
    }
}

// Zmiany parametrów w trakcie (numer bloku po 128 próbek).
static void scenario_params(int block, SetFn set) {
    switch (block) {
    case 0:
        set(0, 1, 1.0f);   // Ensemble wł.
        set(1, 3, 0.6f);   // Intensity
        set(1, 6, 1.0f);   // wyjście stereo
        break;
    case 300: set(0, 2, 1.0f); set(2, 0, 0.7f); break;                  // Lo-Fi wł., Loss
    case 600: set(2, 2, 0.5f); set(2, 3, 1.0f); break;                  // pakiety, Repeat
    case 900: set(1, 2, 1.0f); set(1, 4, 0.7f); set(1, 5, 0.8f); break; // vibrato
    case 1200: set(2, 4, 0.2f); set(2, 5, 0.4f); break;                 // filtr LP, pogłos
    case 1500: set(2, 6, 1.0f); break;                                  // FREEZE
    case 1800: set(2, 6, 0.0f); set(2, 1, 1.0f); set(0, 0, 0.6f); break; // Inverse, wzmocnienie
    default: break;
    }
}

#endif
