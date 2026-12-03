#include "FxChain.h"

#include <cmath>
#include <cstring>

namespace {
constexpr float kDefaultGlobal[GLOBAL_COUNT] = {1.0f / 3.0f, 1.0f, 0.0f};

inline float inputGainLinear(float v) { return std::pow(10.0f, (-12.0f + 36.0f * v) / 20.0f); }
} // namespace

FxChain::FxChain() : mEnsemble(chorus_create()), mLofi(lofi_create(0x5EED1234u)) {
    for (int i = 0; i < GLOBAL_COUNT; i++) mGlobal[i].store(kDefaultGlobal[i]);
    mGain = inputGainLinear(kDefaultGlobal[GLOBAL_INPUT_GAIN]);
    mEnsembleMix = kDefaultGlobal[GLOBAL_ENSEMBLE_ON];
    mLofiMix = kDefaultGlobal[GLOBAL_LOFI_ON];
}

FxChain::~FxChain() {
    mRecorder.stop();
    chorus_destroy(mEnsemble);
    lofi_destroy(mLofi);
}

bool FxChain::prepare(double sampleRate) {
    if (!mEnsemble || !mLofi) return false;
    if (chorus_prepare(mEnsemble, sampleRate, 2) != 0) return false;
    if (lofi_prepare(mLofi, sampleRate, 2) != 0) return false;
    mSampleRate = sampleRate;
    mSmoothCoef = (float)std::exp(-1.0 / (0.02 * sampleRate)); // 20 ms
    mGain = inputGainLinear(mGlobal[GLOBAL_INPUT_GAIN].load());
    mEnsembleMix = mGlobal[GLOBAL_ENSEMBLE_ON].load();
    mLofiMix = mGlobal[GLOBAL_LOFI_ON].load();
    return true;
}

void FxChain::setParam(int effect, int index, float value) {
    switch (effect) {
    case FX_GLOBAL:
        if (index >= 0 && index < GLOBAL_COUNT && value == value) {
            value = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
            if (index != GLOBAL_INPUT_GAIN) value = value >= 0.5f ? 1.0f : 0.0f;
            mGlobal[index].store(value, std::memory_order_relaxed);
        }
        break;
    case FX_ENSEMBLE: chorus_set_param(mEnsemble, index, value); break;
    case FX_LOFI: lofi_set_param(mLofi, index, value); break;
    default: break;
    }
}

float FxChain::getParam(int effect, int index) const {
    switch (effect) {
    case FX_GLOBAL: return (index >= 0 && index < GLOBAL_COUNT) ? mGlobal[index].load() : 0.0f;
    case FX_ENSEMBLE: return chorus_get_param(mEnsemble, index);
    case FX_LOFI: return lofi_get_param(mLofi, index);
    default: return 0.0f;
    }
}

void FxChain::process(const float *in, int inFrames, float *out, int outChannels, int frames) {
    const float gainTarget = inputGainLinear(mGlobal[GLOBAL_INPUT_GAIN].load(std::memory_order_relaxed));
    const float ensTarget = mGlobal[GLOBAL_ENSEMBLE_ON].load(std::memory_order_relaxed);
    const float lofiTarget = mGlobal[GLOBAL_LOFI_ON].load(std::memory_order_relaxed);
    const float sm = mSmoothCoef;
    float inPeak = 0.0f, outPeak = 0.0f;

    for (int pos = 0; pos < frames; pos += kChunk) {
        const int n = frames - pos < kChunk ? frames - pos : kChunk;

        for (int i = 0; i < n; i++) {
            int src = pos + i;
            float x = src < inFrames ? in[src] : 0.0f;
            if (std::fabs(x) > inPeak) inPeak = std::fabs(x);
            mGain = gainTarget + sm * (mGain - gainTarget);
            mL[i] = mR[i] = x * mGain;
        }

        // Każdy efekt liczy się cały czas, a włącznik płynnie miesza wynik z wejściem – bez trzasków.
        float *bufs[2] = {mL, mR};
        std::memcpy(mDryL, mL, sizeof(float) * n);
        std::memcpy(mDryR, mR, sizeof(float) * n);
        chorus_process(mEnsemble, (const float *const *)bufs, bufs, 2, n);
        for (int i = 0; i < n; i++) {
            mEnsembleMix = ensTarget + sm * (mEnsembleMix - ensTarget);
            mL[i] = mDryL[i] + mEnsembleMix * (mL[i] - mDryL[i]);
            mR[i] = mDryR[i] + mEnsembleMix * (mR[i] - mDryR[i]);
        }

        std::memcpy(mDryL, mL, sizeof(float) * n);
        std::memcpy(mDryR, mR, sizeof(float) * n);
        lofi_process(mLofi, (const float *const *)bufs, bufs, 2, n);
        for (int i = 0; i < n; i++) {
            mLofiMix = lofiTarget + sm * (mLofiMix - lofiTarget);
            mL[i] = mDryL[i] + mLofiMix * (mL[i] - mDryL[i]);
            mR[i] = mDryR[i] + mLofiMix * (mR[i] - mDryR[i]);
        }

        for (int i = 0; i < n; i++) {
            float l = mL[i], r = mR[i];
            // Bezpiecznik przed przesterowaniem przetwornika.
            l = l > 1.0f ? 1.0f : (l < -1.0f ? -1.0f : l);
            r = r > 1.0f ? 1.0f : (r < -1.0f ? -1.0f : r);
            if (std::fabs(l) > outPeak) outPeak = std::fabs(l);
            if (std::fabs(r) > outPeak) outPeak = std::fabs(r);
            mStereo[2 * i] = l;
            mStereo[2 * i + 1] = r;
            float *o = out + (size_t)(pos + i) * outChannels;
            if (outChannels == 1) {
                o[0] = 0.5f * (l + r);
            } else {
                o[0] = l;
                o[1] = r;
                for (int c = 2; c < outChannels; c++) o[c] = 0.0f;
            }
        }
        mRecorder.push(mStereo, n);
    }

    if (inPeak > mInPeak.load(std::memory_order_relaxed)) mInPeak.store(inPeak, std::memory_order_relaxed);
    if (outPeak > mOutPeak.load(std::memory_order_relaxed)) mOutPeak.store(outPeak, std::memory_order_relaxed);
}
