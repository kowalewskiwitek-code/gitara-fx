package pl.diyfx.gitarafx

import android.Manifest
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.net.Uri
import android.os.Bundle
import android.os.Environment
import android.provider.MediaStore
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import kotlinx.coroutines.delay
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

data class AudioDevice(val id: Int, val label: String, val type: Int)

private val Accent = Color(0xFF8CCBFF)
private val CardColor = Color(0xFF1E2228)
private val Warning = Color(0xFFFFB74D)

class MainActivity : ComponentActivity() {
    private lateinit var store: ParamStore
    private val engineRunning = mutableStateOf(false)
    private val recording = mutableStateOf(false)
    private val message = mutableStateOf<String?>(null)
    private val lastRecording = mutableStateOf<Uri?>(null)
    private val inputs = mutableStateListOf<AudioDevice>()
    private val outputs = mutableStateListOf<AudioDevice>()
    private lateinit var audioManager: AudioManager

    // Wznowienie po powrocie z tła (Android nie daje wejścia audio aplikacji w tle).
    private var resumeOnStart = false
    private var lastInputId = 0
    private var lastOutputId = 0

    private val deviceCallback = object : AudioDeviceCallback() {
        override fun onAudioDevicesAdded(added: Array<out AudioDeviceInfo>) = refreshDevices()
        override fun onAudioDevicesRemoved(removed: Array<out AudioDeviceInfo>) = refreshDevices()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        store = ParamStore(this)
        store.pushAll()
        NativeAudio.setInputChannel(store.inputChannel)
        audioManager = getSystemService(Context.AUDIO_SERVICE) as AudioManager
        audioManager.registerAudioDeviceCallback(deviceCallback, null)
        refreshDevices()
        setContent {
            MaterialTheme(colorScheme = darkColorScheme(primary = Accent, surface = CardColor)) {
                Surface(Modifier.fillMaxSize(), color = Color(0xFF121418)) { App() }
            }
        }
    }

    override fun onStop() {
        super.onStop()
        // Android nie pozwala na wejście audio w tle bez usługi pierwszoplanowej – zatrzymujemy się czysto
        // i wracamy sami, gdy aplikacja znów będzie na ekranie.
        if (recording.value) {
            stopRecording()
            if (lastRecording.value != null) {
                message.value = "Nagrywanie zatrzymane przy wyjściu z aplikacji – zapisano w: Pobrane/Gitara FX"
            }
        }
        resumeOnStart = engineRunning.value
        if (engineRunning.value) stopEngine()
    }

    override fun onStart() {
        super.onStart()
        if (resumeOnStart && ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) {
            resumeOnStart = false
            refreshDevices()
            // Wybrane wcześniej urządzenie mogło zniknąć (odłączony interfejs) – wtedy domyślne.
            val inId = if (inputs.any { it.id == lastInputId }) lastInputId else 0
            val outId = if (outputs.any { it.id == lastOutputId }) lastOutputId else 0
            val note = message.value // np. informacja o zapisanym nagraniu – niech zostanie
            startEngine(inId, outId)
            if (engineRunning.value && note != null) message.value = note
        }
    }

    override fun onDestroy() {
        audioManager.unregisterAudioDeviceCallback(deviceCallback)
        super.onDestroy()
    }

    private fun refreshDevices() {
        fun label(d: AudioDeviceInfo): String {
            val kind = when (d.type) {
                AudioDeviceInfo.TYPE_USB_DEVICE, AudioDeviceInfo.TYPE_USB_HEADSET, AudioDeviceInfo.TYPE_USB_ACCESSORY -> "USB"
                AudioDeviceInfo.TYPE_BUILTIN_MIC -> "Mikrofon telefonu"
                AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "Głośnik telefonu"
                AudioDeviceInfo.TYPE_BUILTIN_EARPIECE -> "Słuchawka telefonu"
                AudioDeviceInfo.TYPE_WIRED_HEADSET -> "Słuchawki z mikrofonem"
                AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "Słuchawki przewodowe"
                AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, AudioDeviceInfo.TYPE_BLUETOOTH_SCO -> "Bluetooth"
                else -> "Urządzenie"
            }
            val name = d.productName?.toString().orEmpty()
            return if (name.isBlank() || name == android.os.Build.MODEL) kind else "$kind: $name"
        }
        val ins = audioManager.getDevices(AudioManager.GET_DEVICES_INPUTS)
            .filter { it.type != AudioDeviceInfo.TYPE_TELEPHONY && it.type != AudioDeviceInfo.TYPE_FM_TUNER }
            .map { AudioDevice(it.id, label(it), it.type) }.distinctBy { it.label }
        val outs = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
            .filter { it.type != AudioDeviceInfo.TYPE_TELEPHONY && it.type != AudioDeviceInfo.TYPE_BUILTIN_EARPIECE }
            .map { AudioDevice(it.id, label(it), it.type) }.distinctBy { it.label }
        inputs.clear(); inputs.addAll(ins)
        outputs.clear(); outputs.addAll(outs)
    }

    private fun isUsb(type: Int) = type == AudioDeviceInfo.TYPE_USB_DEVICE ||
        type == AudioDeviceInfo.TYPE_USB_HEADSET || type == AudioDeviceInfo.TYPE_USB_ACCESSORY

    private fun startEngine(inputId: Int, outputId: Int) {
        store.pushAll()
        NativeAudio.setInputChannel(store.inputChannel)
        val result = NativeAudio.start(inputId, outputId)
        lastInputId = inputId
        lastOutputId = outputId
        if (result == 0) {
            engineRunning.value = true
            message.value = null
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        } else {
            message.value = "Nie udało się uruchomić dźwięku (kod $result). Sprawdź podłączenie interfejsu i spróbuj innego wejścia/wyjścia."
        }
    }

    private fun stopEngine() {
        NativeAudio.stop()
        engineRunning.value = false
        window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    private fun tempRecordingFile() = File(cacheDir, "nagranie.wav")

    private fun startRecording() {
        if (NativeAudio.startRecording(tempRecordingFile().absolutePath)) {
            recording.value = true
            lastRecording.value = null
        } else {
            message.value = "Nie udało się rozpocząć nagrywania."
        }
    }

    private fun stopRecording() {
        NativeAudio.stopRecording()
        recording.value = false
        val uri = saveToDownloads(tempRecordingFile())
        lastRecording.value = uri
        message.value = if (uri != null) "Zapisano w: Pobrane/Gitara FX" else "Nie udało się zapisać nagrania."
    }

    /** Kopiuje nagranie do „Pobrane/Gitara FX” (MediaStore – bez dodatkowych uprawnień). */
    private fun saveToDownloads(file: File): Uri? {
        if (!file.exists() || file.length() <= 44) return null
        val name = "GitaraFX_" + SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date()) + ".wav"
        val values = ContentValues().apply {
            put(MediaStore.MediaColumns.DISPLAY_NAME, name)
            put(MediaStore.MediaColumns.MIME_TYPE, "audio/wav")
            put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/Gitara FX")
            put(MediaStore.MediaColumns.IS_PENDING, 1)
        }
        val resolver = contentResolver
        val uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values) ?: return null
        return try {
            resolver.openOutputStream(uri)?.use { out -> file.inputStream().use { it.copyTo(out) } }
            values.clear()
            values.put(MediaStore.MediaColumns.IS_PENDING, 0)
            resolver.update(uri, values, null, null)
            file.delete()
            uri
        } catch (e: Exception) {
            resolver.delete(uri, null, null)
            null
        }
    }

    private fun share(uri: Uri) {
        val intent = Intent(Intent.ACTION_SEND).apply {
            type = "audio/wav"
            putExtra(Intent.EXTRA_STREAM, uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        startActivity(Intent.createChooser(intent, "Udostępnij nagranie"))
    }

    @Composable
    private fun App() {
        var hasPermission by remember {
            mutableStateOf(ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED)
        }
        val permissionLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { hasPermission = it }

        // 0 = automatycznie: interfejs USB, jeśli jest podłączony.
        var inputChoice by remember { mutableIntStateOf(0) }
        var outputChoice by remember { mutableIntStateOf(0) }
        var inputChannel by remember { mutableIntStateOf(store.inputChannel) }
        var status by remember { mutableStateOf(EngineStatus()) }
        var inMeter by remember { mutableFloatStateOf(0f) }
        var outMeter by remember { mutableFloatStateOf(0f) }

        val usbIn = inputs.firstOrNull { isUsb(it.type) }
        val usbOut = outputs.firstOrNull { isUsb(it.type) }
        val resolvedIn = if (inputChoice != 0) inputChoice else usbIn?.id ?: 0
        val resolvedOut = if (outputChoice != 0) outputChoice else usbOut?.id ?: 0
        val headphonesPresent = outputs.any {
            isUsb(it.type) || it.type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES || it.type == AudioDeviceInfo.TYPE_WIRED_HEADSET
        }
        val speakerRisk = outputs.firstOrNull { it.id == resolvedOut }?.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER ||
            (resolvedOut == 0 && !headphonesPresent)

        val running by engineRunning
        LaunchedEffect(running) {
            while (running) {
                val s = EngineStatus.from(NativeAudio.status())
                status = s
                inMeter = maxOf(s.inputPeak, inMeter * 0.85f)
                outMeter = maxOf(s.outputPeak, outMeter * 0.85f)
                if (s.disconnected) {
                    if (recording.value) stopRecording()
                    stopEngine()
                    message.value = "Dźwięk się zatrzymał – odłączono interfejs albo słuchawki. Podłącz i naciśnij Start."
                }
                delay(80)
            }
            inMeter = 0f; outMeter = 0f
        }

        Column(
            Modifier
                .fillMaxSize()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Text("Gitara FX", fontSize = 26.sp, fontWeight = FontWeight.Black, color = Color.White)

            if (!hasPermission) {
                Section("Dostęp do wejścia audio") {
                    Text("Aplikacja potrzebuje dostępu do wejścia audio (interfejs USB albo mikrofon), żeby przetwarzać gitarę.", color = Color.White)
                    Button(onClick = { permissionLauncher.launch(Manifest.permission.RECORD_AUDIO) }) { Text("Zezwól") }
                }
                return@Column
            }

            Section("Dźwięk") {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    Button(
                        onClick = { if (running) { if (recording.value) stopRecording(); stopEngine() } else startEngine(resolvedIn, resolvedOut) },
                        colors = ButtonDefaults.buttonColors(containerColor = if (running) Color(0xFFE57373) else Accent),
                        modifier = Modifier.height(52.dp).widthIn(min = 120.dp),
                    ) { Text(if (running) "Stop" else "Start", fontSize = 18.sp, fontWeight = FontWeight.Bold, color = Color.Black) }
                    Column {
                        if (running) {
                            val fxLatency = if (store.on(Params.lofiOn) && status.sampleRate > 0)
                                LofiLatencyFrames * 1000f / status.sampleRate else 0f
                            Text("Opóźnienie ok. ${(status.latencyMs + fxLatency).toInt()} ms", color = Color.White)
                            Text("${status.sampleRate} Hz" + if (status.xRuns > 0) " · przerwy: ${status.xRuns}" else "",
                                color = Color.Gray, fontSize = 12.sp)
                        } else {
                            Text("Zatrzymany", color = Color.Gray)
                        }
                    }
                }
                Meter("Wejście", inMeter)
                Meter("Wyjście", outMeter)
                ParamSlider(Params.inputGain)
                if (speakerRisk) {
                    Text("Uwaga: wyjście to głośnik telefonu – grozi sprzężeniem. Podłącz słuchawki albo interfejs.",
                        color = Warning, fontSize = 13.sp)
                }
            }

            Section("Urządzenia") {
                DevicePicker("Wejście", inputs, inputChoice, usbIn, enabled = !running) { inputChoice = it }
                DevicePicker("Wyjście", outputs, outputChoice, usbOut, enabled = !running) { outputChoice = it }
                Text("Kanał wejścia interfejsu", color = Color.Gray, fontSize = 13.sp)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    listOf("Kanał 1", "Kanał 2", "Oba").forEachIndexed { i, name ->
                        FilterChip(selected = inputChannel == i, onClick = { inputChannel = i; store.inputChannel = i }, label = { Text(name) })
                    }
                }
                if (running) Text("Zmiana urządzeń: zatrzymaj dźwięk.", color = Color.Gray, fontSize = 12.sp)
            }

            Section("Nagrywanie") {
                val isRec by recording
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    Button(
                        onClick = { if (isRec) stopRecording() else startRecording() },
                        enabled = running,
                        colors = ButtonDefaults.buttonColors(containerColor = if (isRec) Color(0xFFE57373) else Accent),
                    ) { Text(if (isRec) "Zatrzymaj nagrywanie" else "Nagrywaj", color = Color.Black) }
                    if (isRec) {
                        val s = status.recordSeconds.toInt()
                        Text(String.format("● %d:%02d", s / 60, s % 60), color = Color(0xFFE57373), fontWeight = FontWeight.Bold)
                    }
                }
                lastRecording.value?.let { uri ->
                    OutlinedButton(onClick = { share(uri) }) { Text("Udostępnij ostatnie nagranie") }
                }
                Text("Nagrywa to, co słyszysz (z efektami), do pliku WAV w Pobranych/Gitara FX.", color = Color.Gray, fontSize = 12.sp)
            }

            message.value?.let { Text(it, color = Warning, fontSize = 14.sp) }

            EffectCard(Params.ensembleOn, "Chorus i vibrato w stylu Boss CE-1", Fx.ENSEMBLE) {
                ParamSlider(Params.ensLevel)
                ParamSwitch(Params.ensInput)
                ParamSwitch(Params.ensMode)
                val vib = store.on(Params.ensMode)
                ParamSlider(Params.ensIntensity, dimmed = vib)
                ParamSlider(Params.ensVibRate, dimmed = !vib)
                ParamSlider(Params.ensVibDepth, dimmed = !vib)
                ParamSwitch(Params.ensOutput)
            }

            EffectCard(Params.lofiOn, "Zepsuty cyfrowy dźwięk: kodek, pakiety, filtr, pogłos", Fx.LOFI) {
                ParamSlider(Params.lofiLoss)
                ParamSwitch(Params.lofiMode)
                ParamSlider(Params.lofiPacket)
                ParamSwitch(Params.lofiPacketMode)
                ParamSlider(Params.lofiFilter)
                ParamSlider(Params.lofiVerb)
                ParamSlider(Params.lofiMix)
                ParamSlider(Params.lofiGain)
                val frozen = store.on(Params.lofiFreeze)
                Button(
                    onClick = { store.set(Params.lofiFreeze, if (frozen) 0f else 1f) },
                    colors = ButtonDefaults.buttonColors(containerColor = if (frozen) Color(0xFF80DEEA) else Color(0xFF37474F)),
                    modifier = Modifier.fillMaxWidth().height(56.dp),
                ) { Text(if (frozen) "FREEZE – wł. (stuknij, by puścić)" else "FREEZE", color = if (frozen) Color.Black else Color.White, fontWeight = FontWeight.Bold) }
            }

            Text("Tor: gitara → Vintage Ensemble → Lo-Fi Codec → wyjście. Efekty to własne implementacje w duchu klasycznych pedałów.",
                color = Color.Gray, fontSize = 12.sp)
            Spacer(Modifier.height(24.dp))
        }
    }

    @Composable
    private fun Section(title: String, content: @Composable ColumnScope.() -> Unit) {
        Column(
            Modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(CardColor).padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Text(title, color = Accent, fontWeight = FontWeight.Bold, fontSize = 16.sp)
            content()
        }
    }

    @Composable
    private fun EffectCard(enable: Param, subtitle: String, effect: Int, content: @Composable ColumnScope.() -> Unit) {
        val on = store.on(enable)
        Column(
            Modifier.fillMaxWidth().clip(RoundedCornerShape(16.dp)).background(CardColor).padding(14.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text(enable.name, color = Color.White, fontWeight = FontWeight.Black, fontSize = 19.sp)
                    Text(subtitle, color = Color.Gray, fontSize = 12.sp)
                }
                Switch(checked = on, onCheckedChange = { store.set(enable, if (it) 1f else 0f) })
            }
            Column(Modifier.fillMaxWidth().alpha(if (on) 1f else 0.45f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                content()
            }
            TextButton(onClick = { store.reset(effect) }) { Text("Ustawienia domyślne", fontSize = 12.sp) }
        }
    }

    @Composable
    private fun ParamSlider(p: Param, dimmed: Boolean = false) {
        val v = store[p]
        val alpha = if (dimmed) 0.4f else 1f
        Column {
            Row {
                Text(p.name, color = Color.White.copy(alpha = alpha), modifier = Modifier.weight(1f))
                Text(p.format(v), color = Accent.copy(alpha = alpha), fontSize = 13.sp)
            }
            Slider(value = v, onValueChange = { store.set(p, it) }, modifier = Modifier.height(32.dp))
        }
    }

    @Composable
    private fun ParamSwitch(p: Param) {
        val labels = p.switchLabels ?: return
        val on = store.on(p)
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(p.name, color = Color.White, modifier = Modifier.widthIn(min = 72.dp))
            FilterChip(selected = !on, onClick = { store.set(p, 0f) }, label = { Text(labels.first) })
            FilterChip(selected = on, onClick = { store.set(p, 1f) }, label = { Text(labels.second) })
        }
    }

    @Composable
    private fun Meter(label: String, peak: Float) {
        val clip = peak > 0.95f
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(label, color = Color.Gray, fontSize = 12.sp, modifier = Modifier.width(64.dp))
            LinearProgressIndicator(
                progress = { peak.coerceIn(0f, 1f) },
                color = if (clip) Color(0xFFE57373) else Accent,
                trackColor = Color(0xFF2E343C),
                modifier = Modifier.weight(1f).height(8.dp).clip(RoundedCornerShape(4.dp)),
            )
            Text(if (clip) " PRZESTER" else "", color = Color(0xFFE57373), fontSize = 11.sp)
        }
    }

    @Composable
    private fun DevicePicker(
        label: String, devices: List<AudioDevice>, selected: Int, auto: AudioDevice?,
        enabled: Boolean, onSelect: (Int) -> Unit,
    ) {
        var open by remember { mutableStateOf(false) }
        val autoLabel = "Automatycznie" + (auto?.let { " (${it.label})" } ?: " (domyślne)")
        val current = devices.firstOrNull { it.id == selected }?.label ?: autoLabel
        Box {
            OutlinedButton(onClick = { open = true }, enabled = enabled, modifier = Modifier.fillMaxWidth()) {
                Text("$label: $current", maxLines = 1)
            }
            DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
                DropdownMenuItem(text = { Text(autoLabel) }, onClick = { onSelect(0); open = false })
                devices.forEach { d ->
                    DropdownMenuItem(text = { Text(d.label) }, onClick = { onSelect(d.id); open = false })
                }
            }
        }
    }

    private companion object {
        const val LofiLatencyFrames = 512 // LOFI_LATENCY_SAMPLES
    }
}
