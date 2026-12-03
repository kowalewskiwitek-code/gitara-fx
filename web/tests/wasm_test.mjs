// Test zgodności: fx.wasm (to, co działa w przeglądarce) kontra ta sama ścieżka skompilowana natywnie.
// Użycie: node wasm_test.mjs ../fx.wasm wejście.f32 wyjście_natywne.f32
import { readFileSync } from 'node:fs';

const [wasmPath, inPath, refPath] = process.argv.slice(2);
const RATE = 48000, BLOCK = 128;

const { instance } = await WebAssembly.instantiate(readFileSync(wasmPath), {
  env: { sin: Math.sin, cos: Math.cos, pow: Math.pow, exp: Math.exp, atan2: Math.atan2 },
});
const fx = instance.exports;
const input = new Float32Array(readFileSync(inPath).buffer.slice(0));
const ref = new Float32Array(readFileSync(refPath).buffer.slice(0));

// Te same zmiany parametrów co scenario.h.
const steps = {
  0: [[0, 1, 1.0], [1, 3, 0.6], [1, 6, 1.0]],
  300: [[0, 2, 1.0], [2, 0, 0.7]],
  600: [[2, 2, 0.5], [2, 3, 1.0]],
  900: [[1, 2, 1.0], [1, 4, 0.7], [1, 5, 0.8]],
  1200: [[2, 4, 0.2], [2, 5, 0.4]],
  1500: [[2, 6, 1.0]],
  1800: [[2, 6, 0.0], [2, 1, 1.0], [0, 0, 0.6]],
};

let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('BŁĄD: ' + msg); } };

check(fx.fx_init() === 0, 'fx_init');
check(fx.fx_prepare(RATE) === 0, 'fx_prepare');
const out = new Float32Array(input.length * 2);
const t0 = performance.now();
for (let pos = 0, block = 0; pos < input.length; pos += BLOCK, block++) {
  for (const [e, i, v] of steps[block] ?? []) fx.fx_set(e, i, v);
  // Widoki pamięci tworzone na nowo – pamięć może urosnąć.
  new Float32Array(fx.memory.buffer, fx.fx_input(), BLOCK).set(input.subarray(pos, pos + BLOCK));
  fx.fx_process(BLOCK);
  const l = new Float32Array(fx.memory.buffer, fx.fx_output_l(), BLOCK);
  const r = new Float32Array(fx.memory.buffer, fx.fx_output_r(), BLOCK);
  for (let i = 0; i < BLOCK; i++) { out[2 * (pos + i)] = l[i]; out[2 * (pos + i) + 1] = r[i]; }
}
const elapsed = (performance.now() - t0) / 1000;

let err = 0, energy = 0, maxErr = 0, finite = true;
for (let n = 0; n < out.length; n++) {
  if (!Number.isFinite(out[n])) finite = false;
  const d = out[n] - ref[n];
  err += d * d; energy += ref[n] * ref[n];
  maxErr = Math.max(maxErr, Math.abs(d));
}
const relDb = 10 * Math.log10(err / energy + 1e-30);
check(finite, 'wartości nieskończone');
check(energy > 1, 'wyjście natywne prawie ciche');
check(relDb < -60, `różnica WebAssembly vs natywne: ${relDb.toFixed(1)} dB`);
console.log(`różnica WebAssembly vs natywne: ${relDb.toFixed(1)} dB (maks. ${maxErr.toExponential(2)})`);
console.log(`czas: ${elapsed.toFixed(2)} s na ${input.length / RATE} s dźwięku stereo (${(100 * elapsed / (input.length / RATE)).toFixed(1)}% czasu)`);

if (failures) { console.log(`${failures} błędów`); process.exit(1); }
console.log('Wszystkie testy OK');
