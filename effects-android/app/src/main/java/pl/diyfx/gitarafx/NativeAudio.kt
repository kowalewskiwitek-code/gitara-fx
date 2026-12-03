package pl.diyfx.gitarafx

/** Silnik dźwięku w C++ (Oboe + efekty). */
object NativeAudio {
    init {
        System.loadLibrary("gitarafx")
    }

    /** 0 = OK, inaczej kod błędu Oboe. Identyfikatory urządzeń 0 = domyślne. */
    external fun start(inputDeviceId: Int, outputDeviceId: Int): Int
    external fun stop()
    external fun setParam(effect: Int, index: Int, value: Float)
    external fun setInputChannel(channel: Int)
    external fun status(): FloatArray
    external fun startRecording(path: String): Boolean
    external fun stopRecording(): Boolean
}

/** Odczyt z [NativeAudio.status]. */
data class EngineStatus(
    val running: Boolean = false,
    val disconnected: Boolean = false,
    val sampleRate: Int = 0,
    val latencyMs: Float = 0f,
    val inputPeak: Float = 0f,
    val outputPeak: Float = 0f,
    val recordSeconds: Float = 0f,
    val xRuns: Int = 0,
    val droppedFrames: Int = 0,
) {
    companion object {
        fun from(a: FloatArray) = EngineStatus(
            running = a[0] > 0.5f,
            disconnected = a[1] > 0.5f,
            sampleRate = a[2].toInt(),
            latencyMs = a[3],
            inputPeak = a[4],
            outputPeak = a[5],
            recordSeconds = a[6],
            xRuns = a[7].toInt(),
            droppedFrames = a[8].toInt(),
        )
    }
}
