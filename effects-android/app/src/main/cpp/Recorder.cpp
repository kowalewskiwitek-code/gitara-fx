#include "Recorder.h"

#include <chrono>
#include <cmath>
#include <cstring>

namespace {

void writeU32(FILE *f, uint32_t v) { uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}; fwrite(b, 1, 4, f); }
void writeU16(FILE *f, uint16_t v) { uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)}; fwrite(b, 1, 2, f); }

void writeHeader(FILE *f, int sampleRate, uint32_t dataBytes) {
    fwrite("RIFF", 1, 4, f);
    writeU32(f, 36 + dataBytes);
    fwrite("WAVEfmt ", 1, 8, f);
    writeU32(f, 16);
    writeU16(f, 1);                       // PCM
    writeU16(f, 2);                       // stereo
    writeU32(f, (uint32_t)sampleRate);
    writeU32(f, (uint32_t)sampleRate * 4); // bajtów na sekundę
    writeU16(f, 4);
    writeU16(f, 16);
    fwrite("data", 1, 4, f);
    writeU32(f, dataBytes);
}

} // namespace

Recorder::Recorder() : mRing(new float[kCapacity]) {}

Recorder::~Recorder() { stop(); }

bool Recorder::start(const std::string &path, int sampleRate) {
    if (mRecording.load()) return false;
    mFile = fopen(path.c_str(), "wb");
    if (!mFile) return false;
    mSampleRate = sampleRate;
    writeHeader(mFile, sampleRate, 0);
    mHead.store(0); mTail.store(0);
    mDropped.store(0);
    mFramesWritten.store(0);
    mRecording.store(true, std::memory_order_release);
    mWriter = std::thread([this] { writerLoop(); });
    return true;
}

bool Recorder::stop() {
    if (!mRecording.exchange(false)) return false;
    if (mWriter.joinable()) mWriter.join();
    drain();
    uint64_t frames = mFramesWritten.load();
    uint64_t bytes = frames * 4;
    if (bytes > 0xFFFFFF00ull) bytes = 0xFFFFFF00ull;
    fseek(mFile, 0, SEEK_SET);
    writeHeader(mFile, mSampleRate, (uint32_t)bytes);
    fclose(mFile);
    mFile = nullptr;
    return true;
}

double Recorder::seconds() const {
    return mSampleRate > 0 ? (double)mFramesWritten.load(std::memory_order_relaxed) / mSampleRate : 0.0;
}

void Recorder::push(const float *data, int frames) {
    if (!mRecording.load(std::memory_order_acquire)) return;
    size_t samples = (size_t)frames * 2;
    size_t head = mHead.load(std::memory_order_relaxed), tail = mTail.load(std::memory_order_acquire);
    size_t freeSpace = kCapacity - (head - tail);
    if (samples > freeSpace) { // dysk nie nadąża – lepiej zgubić kawałek nagrania niż zablokować dźwięk
        mDropped.fetch_add((uint32_t)frames, std::memory_order_relaxed);
        return;
    }
    for (size_t i = 0; i < samples; i++) mRing[(head + i) & (kCapacity - 1)] = data[i];
    mHead.store(head + samples, std::memory_order_release);
}

size_t Recorder::drain() {
    if (!mFile) return 0;
    size_t tail = mTail.load(std::memory_order_relaxed), head = mHead.load(std::memory_order_acquire);
    size_t count = (head - tail) & ~(size_t)1; // pełne ramki stereo
    int16_t buf[2048];
    size_t done = 0;
    while (done < count) {
        size_t n = count - done < 2048 ? count - done : 2048;
        for (size_t i = 0; i < n; i++) {
            float v = mRing[(tail + done + i) & (kCapacity - 1)];
            v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
            buf[i] = (int16_t)lrintf(v * 32767.0f);
        }
        fwrite(buf, sizeof(int16_t), n, mFile);
        done += n;
    }
    mTail.store(tail + count, std::memory_order_release);
    mFramesWritten.fetch_add(count / 2, std::memory_order_relaxed);
    return count;
}

void Recorder::writerLoop() {
    while (mRecording.load(std::memory_order_acquire)) {
        drain();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}
