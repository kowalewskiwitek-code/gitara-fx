// Tor efektów niezależny od Oboe (da się go testować na komputerze):
// wejście mono → wzmocnienie → Vintage Ensemble → Lo-Fi → wyjście stereo (+ nagrywanie, wskaźniki).
#pragma once

#include <atomic>

#include "ChorusDSP.h"
#include "LofiDSP.h"
#include "Recorder.h"

enum FxEffect { FX_GLOBAL = 0, FX_ENSEMBLE = 1, FX_LOFI = 2 };

// Parametry FX_GLOBAL.
enum {
    GLOBAL_INPUT_GAIN = 0,   // 0…1 → -12 … +24 dB (1/3 = 0 dB)
    GLOBAL_ENSEMBLE_ON = 1,  // 0/1
    GLOBAL_LOFI_ON = 2,      // 0/1
    GLOBAL_COUNT = 3
};

class FxChain {
public:
    FxChain();
    ~FxChain();

    bool prepare(double sampleRate);           // poza wątkiem audio
    void setParam(int effect, int index, float value);
    float getParam(int effect, int index) const;

    // Wątek audio. `in` – mono, `inFrames` może być mniejsze niż `frames` (reszta = cisza).
    void process(const float *in, int inFrames, float *out, int outChannels, int frames);

    float takeInputPeak() { return mInPeak.exchange(0.0f, std::memory_order_relaxed); }
    float takeOutputPeak() { return mOutPeak.exchange(0.0f, std::memory_order_relaxed); }
    Recorder &recorder() { return mRecorder; }
    double sampleRate() const { return mSampleRate; }

private:
    static constexpr int kChunk = 512;
    ChorusDSP *mEnsemble;
    LofiDSP *mLofi;
    Recorder mRecorder;
    std::atomic<float> mGlobal[GLOBAL_COUNT];
    std::atomic<float> mInPeak{0.0f}, mOutPeak{0.0f};
    double mSampleRate = 48000.0;
    float mSmoothCoef = 0.999f;
    float mGain = 1.0f, mEnsembleMix = 0.0f, mLofiMix = 0.0f;
    float mL[kChunk], mR[kChunk], mDryL[kChunk], mDryR[kChunk], mStereo[kChunk * 2];
};
