// Most Kotlin ↔ C++ (klasa pl.diyfx.gitarafx.NativeAudio).
#include <jni.h>

#include <string>

#include "AudioEngine.h"
#include "FxChain.h"

namespace {
FxChain &chain() {
    static FxChain instance;
    return instance;
}
AudioEngine &engine() {
    static AudioEngine instance(chain());
    return instance;
}
} // namespace

extern "C" {

JNIEXPORT jint JNICALL
Java_pl_diyfx_gitarafx_NativeAudio_start(JNIEnv *, jobject, jint inputId, jint outputId) {
    return engine().startEngine(inputId, outputId);
}

JNIEXPORT void JNICALL
Java_pl_diyfx_gitarafx_NativeAudio_stop(JNIEnv *, jobject) {
    engine().stopEngine();
}

JNIEXPORT void JNICALL
Java_pl_diyfx_gitarafx_NativeAudio_setParam(JNIEnv *, jobject, jint effect, jint index, jfloat value) {
    chain().setParam(effect, index, value);
}

JNIEXPORT void JNICALL
Java_pl_diyfx_gitarafx_NativeAudio_setInputChannel(JNIEnv *, jobject, jint channel) {
    engine().setInputChannel(channel);
}

// [działa 0/1, odłączono 0/1, Hz, opóźnienie ms, szczyt wejścia, szczyt wyjścia, sekundy nagrania,
//  przerwy w dźwięku, zgubione ramki nagrania, urządzenie wejścia, urządzenie wyjścia]
JNIEXPORT jfloatArray JNICALL
Java_pl_diyfx_gitarafx_NativeAudio_status(JNIEnv *env, jobject) {
    AudioEngine &e = engine();
    FxChain &c = chain();
    float values[11] = {
        e.isRunning() ? 1.0f : 0.0f,
        e.wasDisconnected() ? 1.0f : 0.0f,
        (float)e.sampleRate(),
        (float)e.latencyMillis(),
        c.takeInputPeak(),
        c.takeOutputPeak(),
        (float)c.recorder().seconds(),
        (float)e.xRuns(),
        (float)c.recorder().droppedFrames(),
        (float)e.inputDeviceId(),
        (float)e.outputDeviceId(),
    };
    jfloatArray result = env->NewFloatArray(11);
    if (result) env->SetFloatArrayRegion(result, 0, 11, values);
    return result;
}

JNIEXPORT jboolean JNICALL
Java_pl_diyfx_gitarafx_NativeAudio_startRecording(JNIEnv *env, jobject, jstring path) {
    const char *p = env->GetStringUTFChars(path, nullptr);
    std::string file(p ? p : "");
    if (p) env->ReleaseStringUTFChars(path, p);
    int rate = engine().sampleRate() > 0 ? engine().sampleRate() : 48000;
    return chain().recorder().start(file, rate) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_pl_diyfx_gitarafx_NativeAudio_stopRecording(JNIEnv *, jobject) {
    return chain().recorder().stop() ? JNI_TRUE : JNI_FALSE;
}

} // extern "C"
