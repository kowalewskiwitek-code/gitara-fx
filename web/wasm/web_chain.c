// Tor efektów dla przeglądarki (WebAssembly w AudioWorklet), odpowiednik FxChain.cpp z Androida:
// wejście mono → wzmocnienie → Vintage Ensemble → Lo-Fi Codec → wyjście stereo (+ bezpiecznik, wskaźniki).
// Ten sam plik kompiluje się też natywnie – test porównuje wyniki obu wersji.
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "ChorusDSP.h"
#include "LofiDSP.h"

#ifdef __wasm__
#define EXPORT(name) __attribute__((export_name(name)))
#else
#define EXPORT(name)
#endif

enum { FX_GLOBAL = 0, FX_ENSEMBLE = 1, FX_LOFI = 2 };
enum { GLOBAL_INPUT_GAIN = 0, GLOBAL_ENSEMBLE_ON = 1, GLOBAL_LOFI_ON = 2, GLOBAL_COUNT = 3 };
enum { MAX_FRAMES = 1024 };

static ChorusDSP *ensemble;
static LofiDSP *lofi;
static float global[GLOBAL_COUNT] = { 1.0f / 3.0f, 1.0f, 0.0f };
static float smoothCoef = 0.999f, gainNow = 1.0f, ensembleMix = 1.0f, lofiMix = 0.0f;
static float inPeak, outPeak;
static float inBuf[MAX_FRAMES], outL[MAX_FRAMES], outR[MAX_FRAMES], dryL[MAX_FRAMES], dryR[MAX_FRAMES];

static float input_gain(float v) { return powf(10.0f, (-12.0f + 36.0f * v) / 20.0f); }

EXPORT("fx_init") int fx_init(void) {
    if (!ensemble) ensemble = chorus_create();
    if (!lofi) lofi = lofi_create(0x5EED1234u);
    return ensemble && lofi ? 0 : -1;
}

EXPORT("fx_prepare") int fx_prepare(double sampleRate) {
    if (fx_init() != 0) return -1;
    if (chorus_prepare(ensemble, sampleRate, 2) != 0 || lofi_prepare(lofi, sampleRate, 2) != 0) return -1;
    smoothCoef = (float)exp(-1.0 / (0.02 * sampleRate));
    gainNow = input_gain(global[GLOBAL_INPUT_GAIN]);
    ensembleMix = global[GLOBAL_ENSEMBLE_ON];
    lofiMix = global[GLOBAL_LOFI_ON];
    return 0;
}

EXPORT("fx_set") void fx_set(int effect, int index, float value) {
    if (fx_init() != 0 || !(value == value)) return;
    if (effect == FX_GLOBAL) {
        if (index < 0 || index >= GLOBAL_COUNT) return;
        value = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
        if (index != GLOBAL_INPUT_GAIN) value = value >= 0.5f ? 1.0f : 0.0f;
        global[index] = value;
    } else if (effect == FX_ENSEMBLE) {
        chorus_set_param(ensemble, index, value);
    } else if (effect == FX_LOFI) {
        lofi_set_param(lofi, index, value);
    }
}

EXPORT("fx_get") float fx_get(int effect, int index) {
    if (fx_init() != 0) return 0.0f;
    if (effect == FX_GLOBAL) return (index >= 0 && index < GLOBAL_COUNT) ? global[index] : 0.0f;
    if (effect == FX_ENSEMBLE) return chorus_get_param(ensemble, index);
    if (effect == FX_LOFI) return lofi_get_param(lofi, index);
    return 0.0f;
}

EXPORT("fx_input") float *fx_input(void) { return inBuf; }
EXPORT("fx_output_l") float *fx_output_l(void) { return outL; }
EXPORT("fx_output_r") float *fx_output_r(void) { return outR; }
EXPORT("fx_max_frames") int fx_max_frames(void) { return MAX_FRAMES; }
EXPORT("fx_lofi_latency") int fx_lofi_latency(void) { return LOFI_LATENCY_SAMPLES; }

EXPORT("fx_take_in_peak") float fx_take_in_peak(void) { float p = inPeak; inPeak = 0.0f; return p; }
EXPORT("fx_take_out_peak") float fx_take_out_peak(void) { float p = outPeak; outPeak = 0.0f; return p; }

// Przetwarza `frames` próbek z fx_input() do fx_output_l()/fx_output_r().
EXPORT("fx_process") void fx_process(int frames) {
    if (!ensemble || !lofi || frames <= 0) return;
    if (frames > MAX_FRAMES) frames = MAX_FRAMES;
    const float gainTarget = input_gain(global[GLOBAL_INPUT_GAIN]);
    const float ensTarget = global[GLOBAL_ENSEMBLE_ON], lofiTarget = global[GLOBAL_LOFI_ON];
    const float sm = smoothCoef;

    for (int i = 0; i < frames; i++) {
        float x = inBuf[i];
        if (fabsf(x) > inPeak) inPeak = fabsf(x);
        gainNow = gainTarget + sm * (gainNow - gainTarget);
        outL[i] = outR[i] = x * gainNow;
    }

    // Efekty liczą się cały czas; włącznik płynnie miesza wynik – bez trzasków.
    float *bufs[2] = { outL, outR };
    memcpy(dryL, outL, sizeof(float) * (size_t)frames);
    memcpy(dryR, outR, sizeof(float) * (size_t)frames);
    chorus_process(ensemble, (const float *const *)bufs, bufs, 2, frames);
    for (int i = 0; i < frames; i++) {
        ensembleMix = ensTarget + sm * (ensembleMix - ensTarget);
        outL[i] = dryL[i] + ensembleMix * (outL[i] - dryL[i]);
        outR[i] = dryR[i] + ensembleMix * (outR[i] - dryR[i]);
    }

    memcpy(dryL, outL, sizeof(float) * (size_t)frames);
    memcpy(dryR, outR, sizeof(float) * (size_t)frames);
    lofi_process(lofi, (const float *const *)bufs, bufs, 2, frames);
    for (int i = 0; i < frames; i++) {
        lofiMix = lofiTarget + sm * (lofiMix - lofiTarget);
        float l = dryL[i] + lofiMix * (outL[i] - dryL[i]);
        float r = dryR[i] + lofiMix * (outR[i] - dryR[i]);
        l = l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l); // bezpiecznik
        r = r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r);
        if (fabsf(l) > outPeak) outPeak = fabsf(l);
        if (fabsf(r) > outPeak) outPeak = fabsf(r);
        outL[i] = l;
        outR[i] = r;
    }
}
