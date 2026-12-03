// Nagrywanie wyjścia do pliku WAV (16 bit, stereo) bez blokowania wątku audio:
// wątek audio wrzuca próbki do bufora pierścieniowego (jeden producent, jeden konsument),
// a osobny wątek zapisuje je na dysk.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>

class Recorder {
public:
    Recorder();
    ~Recorder();

    // Wątek UI.
    bool start(const std::string &path, int sampleRate);
    bool stop();                 // dopisuje nagłówek i zamyka plik
    bool isRecording() const { return mRecording.load(std::memory_order_acquire); }
    double seconds() const;
    uint32_t droppedFrames() const { return mDropped.load(std::memory_order_relaxed); }

    // Wątek audio: ramki stereo z przeplotem. Bez alokacji i blokad.
    void push(const float *interleavedStereo, int frames);

private:
    void writerLoop();
    size_t drain();

    static constexpr size_t kCapacity = 1u << 19; // próbek (ok. 5 s stereo przy 48 kHz)
    std::unique_ptr<float[]> mRing;
    std::atomic<size_t> mHead{0}, mTail{0};
    std::atomic<bool> mRecording{false};
    std::atomic<uint32_t> mDropped{0};
    std::atomic<uint64_t> mFramesWritten{0};
    std::thread mWriter;
    FILE *mFile = nullptr;
    int mSampleRate = 48000;
};
