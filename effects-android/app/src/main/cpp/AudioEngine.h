// Strumienie Oboe: jednoczesne wejście (gitara) i wyjście (słuchawki) w trybie niskiego opóźnienia.
#pragma once

#include <atomic>
#include <memory>
#include <mutex>

#include <oboe/Oboe.h>
#include <oboe/FullDuplexStream.h>

#include "FxChain.h"

// W Oboe 1.9.0 FullDuplexStream obsługuje tylko dane, więc obsługa błędów jest osobno.
class AudioEngine : public oboe::FullDuplexStream, public oboe::AudioStreamErrorCallback {
public:
    explicit AudioEngine(FxChain &chain) : mChain(chain) {}
    ~AudioEngine() { stopEngine(); }

    // 0 = OK; ujemne = kod błędu Oboe. Identyfikatory urządzeń 0 = domyślne.
    // (Nazwy inne niż start()/stop() z FullDuplexStream, żeby ich nie przesłaniać.)
    int startEngine(int inputDeviceId, int outputDeviceId);
    void stopEngine();

    // Które wejście interfejsu to gitara: 0 = kanał 1, 1 = kanał 2, 2 = suma obu.
    void setInputChannel(int channel) { mInputChannel.store(channel < 0 ? 0 : (channel > 2 ? 2 : channel)); }

    bool isRunning() const { return mRunning.load(); }
    bool wasDisconnected() const { return mDisconnected.load(); }
    int sampleRate() const { return mSampleRate; }
    double latencyMillis();
    int xRuns();
    int inputDeviceId() const { return mInputDeviceId; }
    int outputDeviceId() const { return mOutputDeviceId; }

    oboe::DataCallbackResult onBothStreamsReady(const void *inputData, int numInputFrames,
                                                void *outputData, int numOutputFrames) override;
    void onErrorAfterClose(oboe::AudioStream *stream, oboe::Result error) override;

private:
    oboe::Result openStreams(int inputDeviceId, int outputDeviceId, oboe::InputPreset preset);
    void closeStreams();

    FxChain &mChain;
    std::mutex mLock;
    std::shared_ptr<oboe::AudioStream> mInput, mOutput;
    std::atomic<bool> mRunning{false}, mDisconnected{false};
    std::atomic<int> mInputChannel{0};
    int mSampleRate = 0, mInputChannels = 1, mOutputChannels = 2;
    int mInputDeviceId = 0, mOutputDeviceId = 0;
    static constexpr int kMaxFrames = 8192;
    float mMono[kMaxFrames];
};
