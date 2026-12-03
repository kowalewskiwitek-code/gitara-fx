#include "AudioEngine.h"

#include <android/log.h>

#define LOG_TAG "GitaraFX"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

oboe::Result AudioEngine::openStreams(int inputDeviceId, int outputDeviceId, oboe::InputPreset preset) {
    oboe::AudioStreamBuilder out;
    out.setDirection(oboe::Direction::Output)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Exclusive)
        ->setFormat(oboe::AudioFormat::Float)
        ->setChannelCount(2)
        ->setFormatConversionAllowed(true)
        ->setChannelConversionAllowed(true)
        ->setDataCallback(this)
        ->setErrorCallback(this);
    if (outputDeviceId > 0) out.setDeviceId(outputDeviceId);
    oboe::Result result = out.openStream(mOutput);
    if (result != oboe::Result::OK) {
        LOGE("Wyjście: %s", oboe::convertToText(result));
        return result;
    }
    mSampleRate = mOutput->getSampleRate();

    // Wejście z tą samą częstotliwością co wyjście; dwa kanały, żeby dało się wybrać wejście interfejsu.
    oboe::AudioStreamBuilder in;
    in.setDirection(oboe::Direction::Input)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Exclusive)
        ->setFormat(oboe::AudioFormat::Float)
        ->setChannelCount(2)
        ->setSampleRate(mSampleRate)
        ->setFormatConversionAllowed(true)
        ->setChannelConversionAllowed(true)
        ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
        ->setInputPreset(preset)
        ->setErrorCallback(this);
    if (inputDeviceId > 0) in.setDeviceId(inputDeviceId);
    result = in.openStream(mInput);
    if (result != oboe::Result::OK) {
        LOGE("Wejście: %s", oboe::convertToText(result));
        return result;
    }

    mInputChannels = mInput->getChannelCount();
    mOutputChannels = mOutput->getChannelCount();
    mInputDeviceId = mInput->getDeviceId();
    mOutputDeviceId = mOutput->getDeviceId();
    // Najmniejszy bezpieczny bufor: dwa „bursty”.
    mOutput->setBufferSizeInFrames(mOutput->getFramesPerBurst() * 2);
    LOGI("Start: %d Hz, wejście %d kan. (urz. %d), wyjście %d kan. (urz. %d), burst %d",
         mSampleRate, mInputChannels, mInputDeviceId, mOutputChannels, mOutputDeviceId,
         mOutput->getFramesPerBurst());
    return oboe::Result::OK;
}

void AudioEngine::closeStreams() {
    setInputStream(nullptr);
    setOutputStream(nullptr);
    if (mInput) { mInput->close(); mInput.reset(); }
    if (mOutput) { mOutput->close(); mOutput.reset(); }
}

int AudioEngine::startEngine(int inputDeviceId, int outputDeviceId) {
    std::lock_guard<std::mutex> guard(mLock);
    if (mRunning.load()) return 0;
    closeStreams();
    mDisconnected.store(false);

    // „Unprocessed” = bez redukcji szumów i automatycznej głośności; nie każdy telefon to obsługuje.
    oboe::Result result = openStreams(inputDeviceId, outputDeviceId, oboe::InputPreset::Unprocessed);
    if (result != oboe::Result::OK) {
        closeStreams();
        result = openStreams(inputDeviceId, outputDeviceId, oboe::InputPreset::VoiceRecognition);
    }
    if (result != oboe::Result::OK) {
        closeStreams();
        return static_cast<int>(result);
    }
    if (!mChain.prepare(mSampleRate)) {
        closeStreams();
        return static_cast<int>(oboe::Result::ErrorNoMemory);
    }
    setInputStream(mInput.get());
    setOutputStream(mOutput.get());
    result = FullDuplexStream::start();
    if (result != oboe::Result::OK) {
        LOGE("Start: %s", oboe::convertToText(result));
        closeStreams();
        return static_cast<int>(result);
    }
    mRunning.store(true);
    return 0;
}

void AudioEngine::stopEngine() {
    std::lock_guard<std::mutex> guard(mLock);
    if (mInput || mOutput) {
        FullDuplexStream::stop();
        closeStreams();
    }
    mRunning.store(false);
}

double AudioEngine::latencyMillis() {
    std::lock_guard<std::mutex> guard(mLock);
    if (!mRunning.load() || !mInput || !mOutput) return 0.0;
    auto out = mOutput->calculateLatencyMillis();
    auto in = mInput->calculateLatencyMillis();
    double total = 0.0;
    if (out) total += out.value();
    if (in) total += in.value();
    return total;
}

int AudioEngine::xRuns() {
    std::lock_guard<std::mutex> guard(mLock);
    if (!mOutput) return 0;
    auto x = mOutput->getXRunCount();
    return x ? x.value() : 0;
}

oboe::DataCallbackResult AudioEngine::onBothStreamsReady(const void *inputData, int numInputFrames,
                                                         void *outputData, int numOutputFrames) {
    const float *in = static_cast<const float *>(inputData);
    const int frames = numInputFrames < kMaxFrames ? numInputFrames : kMaxFrames;
    const int channels = mInputChannels, select = mInputChannel.load(std::memory_order_relaxed);
    for (int i = 0; i < frames; i++) {
        const float *f = in + (size_t)i * channels;
        if (channels < 2) mMono[i] = f[0];
        else if (select == 0) mMono[i] = f[0];
        else if (select == 1) mMono[i] = f[1];
        else mMono[i] = 0.5f * (f[0] + f[1]);
    }
    mChain.process(mMono, frames, static_cast<float *>(outputData), mOutputChannels, numOutputFrames);
    return oboe::DataCallbackResult::Continue;
}

void AudioEngine::onErrorAfterClose(oboe::AudioStream *, oboe::Result error) {
    // Np. odłączony interfejs USB albo słuchawki. UI to wykryje i zatrzyma silnik.
    LOGE("Strumień zamknięty: %s", oboe::convertToText(error));
    mDisconnected.store(true);
    mRunning.store(false);
}
