// Gitara FX w przeglądarce: interfejs, wejście audio, AudioWorklet z fx.wasm, nagrywanie WAV.

// ---- Parametry (te same co w aplikacji na Androida: effects-android/.../Params.kt) ----------

const FX = { GLOBAL: 0, ENSEMBLE: 1, LOFI: 2 };
const pct = (v) => `${Math.round(v * 100)}%`;
const db = (min, max) => (v) => { const d = min + (max - min) * v; return `${d > 0.05 ? '+' : ''}${d.toFixed(1)} dB`; };
const hz = (min, max) => (v) => `${(min * Math.pow(max / min, v)).toFixed(2)} Hz`;
const freq = (f) => (f >= 1000 ? `${(f / 1000).toFixed(1)} kHz` : `${Math.round(f)} Hz`);
const filterFmt = (v) => { // zgodne z update_filter() w LofiDSP.c
  const off = Math.abs(v - 0.5);
  if (off < 0.03) return 'wyłączony';
  const a = Math.min(1, Math.max(0, (off - 0.03) / 0.47));
  return v > 0.5 ? `górnoprzep. ${freq(30 * Math.pow(5000 / 30, a))}` : `dolnoprzep. ${freq(18000 * Math.pow(250 / 18000, a))}`;
};

const P = {
  gain:        { e: FX.GLOBAL, i: 0, name: 'Wzmocnienie wejścia', def: 1 / 3, fmt: db(-12, 24) },
  ensOn:       { e: FX.GLOBAL, i: 1, def: 1, onOff: true },
  lofiOn:      { e: FX.GLOBAL, i: 2, def: 0, onOff: true },
  ensLevel:    { e: FX.ENSEMBLE, i: 0, name: 'Level', def: 0.8, fmt: db(-24, 6) },
  ensInput:    { e: FX.ENSEMBLE, i: 1, name: 'Input', def: 0, sw: ['Normal', 'High'] },
  ensMode:     { e: FX.ENSEMBLE, i: 2, name: 'Tryb', def: 0, sw: ['Chorus', 'Vibrato'] },
  ensIntensity:{ e: FX.ENSEMBLE, i: 3, name: 'Intensity', def: 0.4, fmt: hz(0.42, 3.08) },
  ensVibRate:  { e: FX.ENSEMBLE, i: 4, name: 'Vibrato Rate', def: 0.4, fmt: hz(3.08, 11.1) },
  ensVibDepth: { e: FX.ENSEMBLE, i: 5, name: 'Vibrato Depth', def: 0.5, fmt: pct },
  ensOutput:   { e: FX.ENSEMBLE, i: 6, name: 'Wyjście', def: 0, sw: ['Mono', 'Stereo'] },
  lofiLoss:    { e: FX.LOFI, i: 0, name: 'Loss', def: 0.5, fmt: pct },
  lofiMode:    { e: FX.LOFI, i: 1, name: 'Tryb', def: 0, sw: ['Standard', 'Inverse'] },
  lofiPacket:  { e: FX.LOFI, i: 2, name: 'Packet', def: 0, fmt: pct },
  lofiPMode:   { e: FX.LOFI, i: 3, name: 'Pakiety', def: 0, sw: ['Drop', 'Repeat'] },
  lofiFilter:  { e: FX.LOFI, i: 4, name: 'Filter', def: 0.5, fmt: filterFmt },
  lofiVerb:    { e: FX.LOFI, i: 5, name: 'Verb', def: 0.2, fmt: pct },
  lofiFreeze:  { e: FX.LOFI, i: 6, def: 0, onOff: true, transient: true },
  lofiMix:     { e: FX.LOFI, i: 7, name: 'Mix', def: 1, fmt: pct },
  lofiGain:    { e: FX.LOFI, i: 8, name: 'Gain', def: 0.8, fmt: db(-24, 6) },
};
const LAYOUT = {
  ensemble: ['ensLevel', 'ensInput', 'ensMode', 'ensIntensity', 'ensVibRate', 'ensVibDepth', 'ensOutput'],
  lofi: ['lofiLoss', 'lofiMode', 'lofiPacket', 'lofiPMode', 'lofiFilter', 'lofiVerb', 'lofiMix', 'lofiGain'],
};

// ---- Stan i zapis ustawień ------------------------------------------------------------------

const STORE_KEY = 'gitarafx.params.v1';
const values = {};
const saved = JSON.parse(localStorage.getItem(STORE_KEY) || '{}');
for (const [k, p] of Object.entries(P)) values[k] = p.transient ? p.def : (saved[k] ?? p.def);
let inputChannel = Number(localStorage.getItem('gitarafx.channel') || 0);
let deviceId = localStorage.getItem('gitarafx.device') || '';

function persist() {
  const out = {};
  for (const [k, p] of Object.entries(P)) if (!p.transient) out[k] = values[k];
  localStorage.setItem(STORE_KEY, JSON.stringify(out));
}

const $ = (id) => document.getElementById(id);
const ui = {}; // odświeżanie kontrolek: klucz → funkcja

function setParam(key, value, { save = true } = {}) {
  const p = P[key];
  values[key] = p.sw || p.onOff ? (value >= 0.5 ? 1 : 0) : Math.min(1, Math.max(0, value));
  engine.node?.port.postMessage({ type: 'set', effect: p.e, index: p.i, value: values[key] });
  if (save) persist();
  ui[key]?.();
  refreshDim();
}

// ---- Budowa interfejsu ----------------------------------------------------------------------

function slider(key) {
  const p = P[key];
  const wrap = document.createElement('div');
  wrap.className = 'param';
  wrap.innerHTML = `<div class="top"><span>${p.name}</span><span class="value"></span></div>
    <input type="range" min="0" max="1" step="0.001" aria-label="${p.name}">`;
  const input = wrap.querySelector('input'), value = wrap.querySelector('.value');
  input.addEventListener('input', () => setParam(key, Number(input.value), { save: false }));
  input.addEventListener('change', () => persist());
  input.addEventListener('dblclick', () => setParam(key, p.def));
  ui[key] = () => { input.value = values[key]; value.textContent = p.fmt(values[key]); };
  ui[key]();
  return wrap;
}

function toggle(key) {
  const p = P[key];
  const wrap = document.createElement('div');
  wrap.className = 'toggle';
  wrap.innerHTML = `<span>${p.name}</span><div class="chips"><button>${p.sw[0]}</button><button>${p.sw[1]}</button></div>`;
  const [a, b] = wrap.querySelectorAll('button');
  a.addEventListener('click', () => setParam(key, 0));
  b.addEventListener('click', () => setParam(key, 1));
  ui[key] = () => { a.classList.toggle('on', values[key] < 0.5); b.classList.toggle('on', values[key] >= 0.5); };
  ui[key]();
  return wrap;
}

function build() {
  $('gainSlot').append(slider('gain'));
  for (const [section, keys] of Object.entries(LAYOUT)) {
    const box = document.querySelector(`#${section} .controls`);
    for (const key of keys) box.append(P[key].sw ? toggle(key) : slider(key));
  }
  for (const [key, id] of [['ensOn', 'ensOn'], ['lofiOn', 'lofiOn']]) {
    const box = $(id);
    box.addEventListener('change', () => setParam(key, box.checked ? 1 : 0));
    ui[key] = () => { box.checked = values[key] >= 0.5; };
    ui[key]();
  }
  $('freeze').addEventListener('click', () => setParam('lofiFreeze', values.lofiFreeze >= 0.5 ? 0 : 1, { save: false }));
  ui.lofiFreeze = () => {
    const on = values.lofiFreeze >= 0.5;
    $('freeze').classList.toggle('on', on);
    $('freeze').textContent = on ? 'FREEZE – wł. (stuknij, by puścić)' : 'FREEZE';
  };
  ui.lofiFreeze();
  for (const btn of document.querySelectorAll('.reset')) {
    btn.addEventListener('click', () => {
      for (const [k, p] of Object.entries(P)) if (p.e === Number(btn.dataset.effect)) setParam(k, p.def);
    });
  }
  const chips = $('channel').querySelectorAll('button');
  const refreshChannel = () => chips.forEach((c) => c.classList.toggle('on', Number(c.dataset.v) === inputChannel));
  chips.forEach((c) => c.addEventListener('click', () => {
    inputChannel = Number(c.dataset.v);
    localStorage.setItem('gitarafx.channel', String(inputChannel));
    engine.node?.port.postMessage({ type: 'inputChannel', channel: inputChannel });
    refreshChannel();
  }));
  refreshChannel();
  $('device').addEventListener('change', () => {
    deviceId = $('device').value;
    localStorage.setItem('gitarafx.device', deviceId);
    if (engine.wanted) { closeAudio(); openAudio(); }
  });
  $('start').addEventListener('click', onStartButton);
  $('record').addEventListener('click', () => (recorder.on ? stopRecording() : startRecording()));
  $('share').addEventListener('click', shareRecording);
  refreshDim();
}

function refreshDim() {
  const vib = values.ensMode >= 0.5;
  for (const [key, dim] of [['ensIntensity', vib], ['ensVibRate', !vib], ['ensVibDepth', !vib]]) {
    document.querySelector(`#ensemble .controls > :nth-child(${LAYOUT.ensemble.indexOf(key) + 1})`)?.classList.toggle('dim', dim);
  }
  $('ensemble').classList.toggle('off', values.ensOn < 0.5);
  $('lofi').classList.toggle('off', values.lofiOn < 0.5);
}

function message(text) {
  $('message').hidden = !text;
  $('message').textContent = text || '';
}

// ---- Silnik ---------------------------------------------------------------------------------
// Cykl życia jak w stroiku (Guitar-TUNER, „auto-resume”): iOS wstrzymuje dźwięk albo odcina mikrofon,
// gdy strona jest w tle, przy połączeniu czy Siri. Po powrocie silnik sam wraca do pracy.

const engine = {
  ctx: null, node: null, stream: null, source: null, wakeLock: null, sampleRate: 0, lofiLatency: 512,
  wanted: false,     // użytkownik nacisnął Start (i nie nacisnął Stop)
  starting: false,
  lastSound: 0,      // ostatni blok wejścia, który nie był cyfrową ciszą
  lastRevive: 0,
};
let wasmBytes = null;
const meters = { in: 0, out: 0 };
const withTimeout = (promise, ms) => Promise.race([promise, new Promise((r) => setTimeout(r, ms))]);

async function keepAwake() {
  if (!engine.wanted || document.visibilityState !== 'visible' || (engine.wakeLock && !engine.wakeLock.released)) return;
  try { engine.wakeLock = await navigator.wakeLock?.request('screen'); } catch { /* nieobsługiwane */ }
}

// Start z przycisku.
async function start() {
  engine.wanted = true;
  message('');
  await openAudio();
}

// Stop z przycisku.
function stop() {
  engine.wanted = false;
  closeAudio();
  message('');
  setRunningUi('stopped');
}

async function openAudio() {
  if (engine.starting) return;
  engine.starting = true;
  const AC = window.AudioContext || window.webkitAudioContext;
  if (!AC || !navigator.mediaDevices?.getUserMedia) {
    message('Ta przeglądarka nie obsługuje przetwarzania dźwięku na żywo. Na iPhonie użyj Safari (iOS 15 lub nowszy).');
    engine.wanted = false;
    engine.starting = false;
    return;
  }
  // Na iPhonie AudioContext musi powstać bezpośrednio w obsłudze stuknięcia (jeśli jest stuknięcie).
  const ctx = new AC({ latencyHint: 'interactive' });
  engine.ctx = ctx;
  ctx.resume().catch(() => {});
  setRunningUi('starting');
  try {
    if (navigator.audioSession) navigator.audioSession.type = 'play-and-record';
    const constraints = {
      audio: {
        echoCancellation: false, noiseSuppression: false, autoGainControl: false,
        channelCount: { ideal: 2 }, latency: { ideal: 0 },
        ...(deviceId ? { deviceId: { exact: deviceId } } : {}),
      },
    };
    let stream;
    try {
      stream = await navigator.mediaDevices.getUserMedia(constraints);
    } catch (err) {
      if (err.name !== 'OverconstrainedError' || !deviceId) throw err;
      deviceId = ''; // wybrane urządzenie zniknęło – domyślne
      delete constraints.audio.deviceId;
      stream = await navigator.mediaDevices.getUserMedia(constraints);
    }
    engine.stream = stream;
    await ctx.audioWorklet.addModule('worklet.js');
    wasmBytes ??= await (await fetch('fx.wasm')).arrayBuffer();

    const params = Object.entries(P).map(([k, p]) => [p.e, p.i, values[k]]);
    const node = new AudioWorkletNode(ctx, 'gitara-fx', {
      numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2],
      channelCount: 2, channelCountMode: 'explicit', channelInterpretation: 'discrete',
      processorOptions: { wasm: wasmBytes.slice(0), params, inputChannel },
    });
    node.port.onmessage = (e) => onWorkletMessage(e.data);
    engine.node = node;
    engine.source = ctx.createMediaStreamSource(stream);
    engine.source.connect(node);
    node.connect(ctx.destination);
    // Bez stuknięcia (powrót z tła) resume() może czekać w nieskończoność – nie blokujemy się.
    await withTimeout(ctx.resume(), 600);
    stream.getAudioTracks()[0]?.addEventListener('ended', () => {
      // iOS kończy ślad mikrofonu w tle albo po odłączeniu interfejsu – otwieramy wejście ponownie.
      if (document.visibilityState === 'visible') revive();
    });
    engine.sampleRate = ctx.sampleRate;
    engine.lastSound = performance.now();
    keepAwake();
    await listDevices();
    setRunningUi(ctx.state === 'running' ? 'running' : 'paused');
  } catch (err) {
    closeAudio();
    engine.wanted = false;
    setRunningUi('stopped');
    const denied = err && (err.name === 'NotAllowedError' || err.name === 'SecurityError');
    message(denied
      ? 'Brak zgody na dostęp do wejścia audio. Zezwól w ustawieniach przeglądarki (Safari: aA → Ustawienia witryny → Mikrofon).'
      : `Nie udało się uruchomić dźwięku: ${err?.message || err}`);
  } finally {
    engine.starting = false;
  }
}

function closeAudio() {
  if (recorder.on) finishRecording(true); // zapisz to, co już nagrane
  try { engine.source?.disconnect(); engine.node?.disconnect(); } catch { /* już rozłączone */ }
  if (engine.node) engine.node.port.onmessage = null;
  engine.stream?.getTracks().forEach((t) => t.stop());
  engine.ctx?.close().catch(() => {});
  engine.wakeLock?.release().catch(() => {});
  Object.assign(engine, { ctx: null, node: null, stream: null, source: null, wakeLock: null });
  meters.in = meters.out = 0;
  drawMeters();
}

// Przywraca dźwięk po powrocie z tła, połączeniu, Siri itp.
async function revive() {
  if (!engine.wanted || engine.starting) return;
  const ctx = engine.ctx;
  const track = engine.stream?.getAudioTracks()[0];
  const running = ctx && ctx.state === 'running';
  const dead = !ctx || ctx.state === 'closed' || !track || track.readyState === 'ended'
    || (running && performance.now() - engine.lastSound > 2500); // sama cyfrowa cisza = system odciął wejście
  if (dead && performance.now() - engine.lastRevive < 5000) return; // nie męczymy mikrofonu
  if (dead) {
    engine.lastRevive = performance.now();
    closeAudio();
    await openAudio();
    return;
  }
  if (!running) await withTimeout(ctx.resume().catch(() => {}), 500);
  keepAwake();
  setRunningUi(ctx.state === 'running' ? 'running' : 'paused');
}

async function onStartButton() {
  const ctx = engine.ctx;
  if (engine.wanted && ctx && ctx.state !== 'running' && !engine.starting) {
    // Wstrzymany przez system – to stuknięcie wystarczy, żeby wznowić.
    await withTimeout(ctx.resume().catch(() => {}), 500);
    if (ctx.state === 'running') { engine.lastSound = performance.now(); setRunningUi('running'); return; }
    closeAudio();
    await openAudio();
    return;
  }
  if (engine.wanted) stop(); else start();
}

function onWorkletMessage(m) {
  if (m.type === 'ready') {
    engine.lofiLatency = m.lofiLatency;
    setRunningUi(engine.ctx?.state === 'running' ? 'running' : 'paused');
  } else if (m.type === 'meter') {
    if (m.input > 0) engine.lastSound = performance.now();
    meters.in = Math.max(m.input, meters.in * 0.85);
    meters.out = Math.max(m.output, meters.out * 0.85);
    drawMeters();
  } else if (m.type === 'rec') {
    if (!recorder.collecting) return;
    recorder.chunks.push([m.l, m.r]);
    recorder.frames += m.l.length;
    if (m.last) finishRecording(false);
  } else if (m.type === 'error') {
    stop();
    message(`Błąd silnika dźwięku: ${m.message}`);
  }
}

function drawMeters() {
  for (const [k, id] of [['in', 'In'], ['out', 'Out']]) {
    const v = Math.min(1, meters[k]);
    const bar = $(`meter${id}`);
    bar.style.width = `${(v * 100).toFixed(1)}%`;
    bar.classList.toggle('clip', v > 0.95);
    $(`clip${id}`).textContent = v > 0.95 ? 'PRZESTER' : '';
  }
  if (recorder.on) {
    const s = Math.floor(recorder.frames / (engine.sampleRate || 48000));
    $('recTime').textContent = `● ${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
  }
}

function latencyMs() {
  const ctx = engine.ctx;
  if (!ctx) return 0;
  let s = (ctx.baseLatency || 0) + (ctx.outputLatency || 0);
  const track = engine.stream?.getAudioTracks()[0];
  const inLat = track?.getSettings?.().latency;
  if (typeof inLat === 'number') s += inLat;
  if (values.lofiOn >= 0.5) s += engine.lofiLatency / ctx.sampleRate;
  return Math.round(s * 1000);
}

function setRunningUi(state) {
  const btn = $('start');
  btn.textContent = state === 'stopped' ? 'Start' : state === 'paused' ? 'Wznów' : 'Stop';
  btn.classList.toggle('stop', state === 'running' || state === 'starting');
  $('record').disabled = state !== 'running' && !recorder.on;
  if (state === 'stopped') {
    $('state').textContent = 'Zatrzymany';
    $('details').textContent = '';
  } else if (state === 'starting') {
    $('state').textContent = 'Uruchamianie…';
  } else if (state === 'paused') {
    $('state').textContent = 'Wstrzymany – dotknij ekranu, aby wznowić';
  } else {
    const track = engine.stream?.getAudioTracks()[0];
    $('state').textContent = `Działa · opóźnienie ok. ${latencyMs()} ms`;
    $('details').textContent = `${engine.sampleRate} Hz · ${track?.label || 'wejście audio'}`;
  }
}

async function listDevices() {
  try {
    const devices = (await navigator.mediaDevices.enumerateDevices()).filter((d) => d.kind === 'audioinput');
    const sel = $('device');
    sel.length = 1;
    devices.forEach((d, n) => {
      if (!d.deviceId || d.deviceId === 'default') return;
      sel.add(new Option(d.label || `Wejście ${n + 1}`, d.deviceId));
    });
    sel.value = deviceId && [...sel.options].some((o) => o.value === deviceId) ? deviceId : '';
  } catch { /* lista urządzeń niedostępna */ }
}

navigator.mediaDevices?.addEventListener?.('devicechange', () => listDevices());

document.addEventListener('visibilitychange', () => {
  if (document.visibilityState === 'visible') { keepAwake(); setTimeout(revive, 400); }
});
window.addEventListener('pageshow', (e) => { if (e.persisted) setTimeout(revive, 400); });
// Każde stuknięcie wznawia dźwięk wstrzymany przez iOS.
document.addEventListener('pointerdown', () => {
  const ctx = engine.ctx;
  if (engine.wanted && ctx && ctx.state !== 'running' && ctx.state !== 'closed') {
    ctx.resume().then(() => { if (ctx.state === 'running') { engine.lastSound = performance.now(); setRunningUi('running'); } }).catch(() => {});
  }
});
// Wejście, które przez dłuższą chwilę daje samą cyfrową ciszę, zostało odcięte przez system.
setInterval(() => {
  if (engine.wanted && engine.node && engine.ctx?.state === 'running' && document.visibilityState === 'visible'
    && performance.now() - engine.lastSound > 2500) revive();
}, 1500);

// ---- Nagrywanie ----------------------------------------------------------------------------

const recorder = { on: false, collecting: false, chunks: [], frames: 0, blob: null, url: null, name: '' };

function startRecording() {
  if (!engine.node) return;
  Object.assign(recorder, { on: true, collecting: true, chunks: [], frames: 0 });
  $('recActions').hidden = true;
  $('record').textContent = 'Zatrzymaj nagrywanie';
  $('record').classList.add('stop');
  engine.node.port.postMessage({ type: 'record', on: true });
}

function stopRecording() {
  if (!recorder.on) return;
  recorder.on = false;
  $('record').textContent = 'Nagrywaj';
  $('record').classList.remove('stop');
  if (engine.node) engine.node.port.postMessage({ type: 'record', on: false }); // ostatnia paczka → finishRecording
  else finishRecording(false);
}

// `interrupted`: dźwięk zatrzymał się w trakcie nagrywania – zapisujemy to, co już dotarło.
function finishRecording(interrupted) {
  if (!recorder.collecting) return;
  recorder.collecting = false;
  if (recorder.on) {
    recorder.on = false;
    $('record').textContent = 'Nagrywaj';
    $('record').classList.remove('stop');
  }
  if (interrupted) message('Nagrywanie przerwane (dźwięk się zatrzymał) – zapisano to, co nagrane.');
  const blob = encodeWav(recorder.chunks, recorder.frames, engine.sampleRate || 48000);
  recorder.chunks = [];
  if (recorder.url) URL.revokeObjectURL(recorder.url);
  const stamp = new Date().toISOString().slice(0, 19).replace(/[-:]/g, '').replace('T', '_');
  Object.assign(recorder, { blob, url: URL.createObjectURL(blob), name: `GitaraFX_${stamp}.wav` });
  $('download').href = recorder.url;
  $('download').download = recorder.name;
  $('share').hidden = !(navigator.canShare && navigator.canShare({ files: [new File([blob], recorder.name, { type: 'audio/wav' })] }));
  $('recActions').hidden = false;
  $('recTime').textContent = `${(recorder.frames / (engine.sampleRate || 48000)).toFixed(1)} s`;
}

async function shareRecording() {
  if (!recorder.blob) return;
  try {
    await navigator.share({ files: [new File([recorder.blob], recorder.name, { type: 'audio/wav' })], title: recorder.name });
  } catch { /* anulowano */ }
}

function encodeWav(chunks, frames, rate) {
  const buf = new ArrayBuffer(44 + frames * 4);
  const v = new DataView(buf);
  const str = (o, s) => { for (let i = 0; i < s.length; i++) v.setUint8(o + i, s.charCodeAt(i)); };
  str(0, 'RIFF'); v.setUint32(4, 36 + frames * 4, true); str(8, 'WAVEfmt ');
  v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, 2, true);
  v.setUint32(24, rate, true); v.setUint32(28, rate * 4, true); v.setUint16(32, 4, true); v.setUint16(34, 16, true);
  str(36, 'data'); v.setUint32(40, frames * 4, true);
  let o = 44;
  for (const [l, r] of chunks) {
    for (let i = 0; i < l.length; i++) {
      v.setInt16(o, Math.max(-1, Math.min(1, l[i])) * 32767, true);
      v.setInt16(o + 2, Math.max(-1, Math.min(1, r[i])) * 32767, true);
      o += 4;
    }
  }
  return new Blob([buf], { type: 'audio/wav' });
}

build();
setInterval(() => { if (engine.wanted && engine.node && !engine.starting) setRunningUi(engine.ctx?.state === 'running' ? 'running' : 'paused'); }, 1000);
window.gitaraFx = { engine, values, recorder, setParam, revive }; // do testów i diagnostyki
