package pl.diyfx.gitarafx

import android.content.Context
import androidx.compose.runtime.mutableStateMapOf
import kotlin.math.abs
import kotlin.math.pow
import kotlin.math.roundToInt

/** Numery efektów jak w FxChain.h. */
object Fx {
    const val GLOBAL = 0
    const val ENSEMBLE = 1
    const val LOFI = 2
}

/** Parametr efektu: suwak (0…1 z opisem wartości) albo przełącznik z dwiema nazwami. */
data class Param(
    val effect: Int,
    val index: Int,
    val name: String,
    val default: Float,
    val switchLabels: Pair<String, String>? = null,
    val format: (Float) -> String = { "${(it * 100).roundToInt()}%" },
) {
    val key get() = "p_${effect}_$index"
    val isSwitch get() = switchLabels != null
}

private fun db(min: Float, max: Float): (Float) -> String = { v ->
    val d = min + (max - min) * v
    (if (d > 0.05f) "+" else "") + String.format("%.1f dB", d)
}

private fun hz(min: Float, max: Float): (Float) -> String = { v ->
    String.format("%.2f Hz", min * (max / min).pow(v))
}

private fun freq(f: Double) = if (f >= 1000) String.format("%.1f kHz", f / 1000) else "${f.roundToInt()} Hz"

/** Zgodne z mapowaniem w LofiDSP.c (update_filter). */
private val filterFormat: (Float) -> String = { v ->
    val off = abs(v - 0.5f)
    if (off < 0.03f) "wyłączony" else {
        val a = ((off - 0.03f) / 0.47f).coerceIn(0f, 1f).toDouble()
        if (v > 0.5f) "górnoprzep. " + freq(30.0 * (5000.0 / 30.0).pow(a))
        else "dolnoprzep. " + freq(18000.0 * (250.0 / 18000.0).pow(a))
    }
}

object Params {
    val inputGain = Param(Fx.GLOBAL, 0, "Wzmocnienie wejścia", 1f / 3f, format = db(-12f, 24f))
    val ensembleOn = Param(Fx.GLOBAL, 1, "Vintage Ensemble", 1f, "Wył." to "Wł.")
    val lofiOn = Param(Fx.GLOBAL, 2, "Lo-Fi Codec", 0f, "Wył." to "Wł.")

    // Vintage Ensemble (ChorusDSP.h)
    val ensLevel = Param(Fx.ENSEMBLE, 0, "Level", 0.8f, format = db(-24f, 6f))
    val ensInput = Param(Fx.ENSEMBLE, 1, "Input", 0f, "Normal" to "High")
    val ensMode = Param(Fx.ENSEMBLE, 2, "Tryb", 0f, "Chorus" to "Vibrato")
    val ensIntensity = Param(Fx.ENSEMBLE, 3, "Intensity", 0.4f, format = hz(0.42f, 3.08f))
    val ensVibRate = Param(Fx.ENSEMBLE, 4, "Vibrato Rate", 0.4f, format = hz(3.08f, 11.1f))
    val ensVibDepth = Param(Fx.ENSEMBLE, 5, "Vibrato Depth", 0.5f)
    val ensOutput = Param(Fx.ENSEMBLE, 6, "Wyjście", 0f, "Mono" to "Stereo")

    // Lo-Fi Codec (LofiDSP.h)
    val lofiLoss = Param(Fx.LOFI, 0, "Loss", 0.5f)
    val lofiMode = Param(Fx.LOFI, 1, "Tryb", 0f, "Standard" to "Inverse")
    val lofiPacket = Param(Fx.LOFI, 2, "Packet", 0f)
    val lofiPacketMode = Param(Fx.LOFI, 3, "Pakiety", 0f, "Drop" to "Repeat")
    val lofiFilter = Param(Fx.LOFI, 4, "Filter", 0.5f, format = filterFormat)
    val lofiVerb = Param(Fx.LOFI, 5, "Verb", 0.2f)
    val lofiFreeze = Param(Fx.LOFI, 6, "Freeze", 0f, "Freeze" to "Freeze")
    val lofiMix = Param(Fx.LOFI, 7, "Mix", 1f)
    val lofiGain = Param(Fx.LOFI, 8, "Gain", 0.8f, format = db(-24f, 6f))

    val all = listOf(
        inputGain, ensembleOn, lofiOn,
        ensLevel, ensInput, ensMode, ensIntensity, ensVibRate, ensVibDepth, ensOutput,
        lofiLoss, lofiMode, lofiPacket, lofiPacketMode, lofiFilter, lofiVerb, lofiFreeze, lofiMix, lofiGain,
    )
}

/** Wartości parametrów: stan dla UI, zapis w SharedPreferences i wysyłka do silnika. */
class ParamStore(context: Context) {
    private val prefs = context.getSharedPreferences("params", Context.MODE_PRIVATE)
    private val values = mutableStateMapOf<String, Float>()

    init {
        for (p in Params.all) {
            // FREEZE nie jest zapamiętywany – po starcie zawsze wyłączony.
            values[p.key] = if (p == Params.lofiFreeze) 0f else prefs.getFloat(p.key, p.default)
        }
    }

    operator fun get(p: Param): Float = values[p.key] ?: p.default
    fun on(p: Param): Boolean = get(p) >= 0.5f

    fun set(p: Param, value: Float) {
        val v = value.coerceIn(0f, 1f)
        values[p.key] = v
        NativeAudio.setParam(p.effect, p.index, v)
        if (p != Params.lofiFreeze) prefs.edit().putFloat(p.key, v).apply()
    }

    fun reset(effect: Int) {
        Params.all.filter { it.effect == effect }.forEach { set(it, it.default) }
    }

    /** Wysyła wszystkie wartości do silnika (np. po starcie aplikacji). */
    fun pushAll() {
        for (p in Params.all) NativeAudio.setParam(p.effect, p.index, get(p))
    }

    var inputChannel: Int
        get() = prefs.getInt("input_channel", 0)
        set(value) {
            prefs.edit().putInt("input_channel", value).apply()
            NativeAudio.setInputChannel(value)
        }
}
