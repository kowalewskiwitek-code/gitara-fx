// Procesor dźwięku w wątku audio przeglądarki: silniki efektów z fx.wasm (te same co w aplikacjach).
const MATH = { sin: Math.sin, cos: Math.cos, pow: Math.pow, exp: Math.exp, atan2: Math.atan2 };
const METER_EVERY = 16;      // co ile bloków (po 128 próbek) wysłać wskaźniki (~40 ms)
const REC_CHUNK = 8192;      // próbek na kanał w paczce nagrania

class GitaraFxProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const opts = options.processorOptions || {};
    this.fx = null;
    this.pending = (opts.params || []).slice();
    this.inputChannel = opts.inputChannel || 0;
    this.blocks = 0;
    this.recording = false;
    this.recL = null; this.recR = null; this.recPos = 0;
    this.port.onmessage = (e) => this.onMessage(e.data);

    WebAssembly.instantiate(opts.wasm, { env: MATH }).then(({ instance }) => {
      const fx = instance.exports;
      if (fx.fx_init() !== 0 || fx.fx_prepare(sampleRate) !== 0) throw new Error('fx_prepare');
      for (const [e, i, v] of this.pending) fx.fx_set(e, i, v);
      this.pending = [];
      this.fx = fx;
      this.maxFrames = fx.fx_max_frames();
      this.port.postMessage({ type: 'ready', lofiLatency: fx.fx_lofi_latency(), sampleRate });
    }).catch((err) => this.port.postMessage({ type: 'error', message: String(err) }));
  }

  onMessage(m) {
    if (m.type === 'set') {
      if (this.fx) this.fx.fx_set(m.effect, m.index, m.value);
      else this.pending.push([m.effect, m.index, m.value]);
    } else if (m.type === 'inputChannel') {
      this.inputChannel = m.channel;
    } else if (m.type === 'record') {
      if (m.on) {
        this.recL = new Float32Array(REC_CHUNK);
        this.recR = new Float32Array(REC_CHUNK);
        this.recPos = 0;
        this.recording = true;
      } else if (this.recording) {
        this.recording = false;
        this.flushRecording(true);
      }
    }
  }

  flushRecording(last) {
    if (this.recPos > 0 || last) {
      const l = this.recL.slice(0, this.recPos), r = this.recR.slice(0, this.recPos);
      this.port.postMessage({ type: 'rec', l, r, last }, [l.buffer, r.buffer]);
    }
    this.recPos = 0;
  }

  process(inputs, outputs) {
    const out = outputs[0];
    const L = out[0], R = out[1] || out[0];
    const n = L.length;
    const fx = this.fx;
    if (!fx) { L.fill(0); R.fill(0); return true; }

    const mem = fx.memory.buffer; // widoki co blok – pamięć WebAssembly może urosnąć
    const inBuf = new Float32Array(mem, fx.fx_input(), n);
    const input = inputs[0] || [];
    const a = input[0], b = input[1];
    if (!a) inBuf.fill(0);
    else if (!b || this.inputChannel === 0) inBuf.set(a);
    else if (this.inputChannel === 1) inBuf.set(b);
    else for (let i = 0; i < n; i++) inBuf[i] = 0.5 * (a[i] + b[i]);

    fx.fx_process(n);
    const outL = new Float32Array(mem, fx.fx_output_l(), n);
    const outR = new Float32Array(mem, fx.fx_output_r(), n);
    L.set(outL);
    if (R !== L) R.set(outR);

    if (this.recording) {
      const room = REC_CHUNK - this.recPos;
      const k = Math.min(room, n);
      this.recL.set(outL.subarray(0, k), this.recPos);
      this.recR.set(outR.subarray(0, k), this.recPos);
      this.recPos += k;
      if (this.recPos >= REC_CHUNK) {
        this.flushRecording(false);
        this.recL = new Float32Array(REC_CHUNK);
        this.recR = new Float32Array(REC_CHUNK);
        if (k < n) {
          this.recL.set(outL.subarray(k), 0);
          this.recR.set(outR.subarray(k), 0);
          this.recPos = n - k;
        }
      }
    }

    if (++this.blocks >= METER_EVERY) {
      this.blocks = 0;
      this.port.postMessage({ type: 'meter', input: fx.fx_take_in_peak(), output: fx.fx_take_out_peak() });
    }
    return true;
  }
}

registerProcessor('gitara-fx', GitaraFxProcessor);
