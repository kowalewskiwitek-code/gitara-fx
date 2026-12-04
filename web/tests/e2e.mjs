// Test całej strony w Chromium ze sztucznym mikrofonem (ton testowy przeglądarki).
// Użycie: node e2e.mjs [plik_zrzutu.png]   (wymaga Playwright i zbudowanego web/fx.wasm)
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');
const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm',
  '.webmanifest': 'application/manifest+json', '.svg': 'image/svg+xml', '.png': 'image/png' };

const server = createServer(async (req, res) => {
  const path = decodeURIComponent(new URL(req.url, 'http://x').pathname);
  try {
    const file = join(ROOT, path.endsWith('/') ? path + 'index.html' : path);
    if (!file.startsWith(ROOT)) throw new Error('poza katalogiem');
    res.writeHead(200, { 'Content-Type': TYPES[extname(file)] || 'application/octet-stream' });
    res.end(await readFile(file));
  } catch { res.writeHead(404); res.end(); }
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const url = `http://127.0.0.1:${server.address().port}/`;

let failures = 0;
const check = (ok, msg) => { if (!ok) { failures++; console.log('BŁĄD: ' + msg); } else console.log('ok: ' + msg); };

const browser = await chromium.launch({
  args: ['--use-fake-device-for-media-stream', '--use-fake-ui-for-media-stream', '--autoplay-policy=no-user-gesture-required'],
});
const { deviceScaleFactor, ...phone } = devices['iPhone 13'];
const context = await browser.newContext({ ...phone, deviceScaleFactor: 1, permissions: ['microphone'] });
const page = await context.newPage();
const errors = [];
page.on('pageerror', (e) => errors.push(String(e)));
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });

try {
  await page.goto(url);
  await page.click('#start');
  await page.waitForFunction(() => document.getElementById('state').textContent.startsWith('Działa'), null, { timeout: 15000 });
  check(true, 'start dźwięku');
  await page.waitForTimeout(1500);
  const inWidth = await page.$eval('#meterIn', (e) => parseFloat(e.style.width));
  const outWidth = await page.$eval('#meterOut', (e) => parseFloat(e.style.width));
  check(inWidth > 1, `wskaźnik wejścia działa (${inWidth}%)`);
  check(outWidth > 1, `wskaźnik wyjścia działa (${outWidth}%)`);

  // Włącz Lo-Fi, zmień parametry, FREEZE.
  await page.click('#lofi .switch');
  await page.$eval('#lofi .controls input[type=range]', (el) => { el.value = '0.8'; el.dispatchEvent(new Event('input')); el.dispatchEvent(new Event('change')); });
  await page.locator('#ensemble .toggle', { hasText: 'Tryb' }).getByRole('button', { name: 'Vibrato' }).click();
  await page.click('#freeze');
  check(await page.$eval('#freeze', (e) => e.classList.contains('on')), 'FREEZE włączony');
  const st = await page.textContent('#state');
  check(/opóźnienie ok\. \d+ ms/.test(st), `opóźnienie pokazane: „${st}”`);

  // Nagrywanie ~2 s.
  await page.click('#record');
  await page.waitForTimeout(2000);
  await page.click('#record');
  await page.waitForSelector('#recActions:not([hidden])', { timeout: 5000 });
  const rec = await page.evaluate(async () => {
    const { recorder, engine } = window.gitaraFx;
    const buf = new DataView(await recorder.blob.arrayBuffer());
    const tag = (o) => String.fromCharCode(...[0, 1, 2, 3].map((i) => buf.getUint8(o + i)));
    let sum = 0; const n = (buf.byteLength - 44) / 2;
    for (let i = 0; i < n; i++) { const s = buf.getInt16(44 + 2 * i, true) / 32768; sum += s * s; }
    return { riff: tag(0), wave: tag(8), dataBytes: buf.getUint32(40, true), size: buf.byteLength,
      seconds: recorder.frames / engine.sampleRate, rms: Math.sqrt(sum / n), name: recorder.name };
  });
  check(rec.riff === 'RIFF' && rec.wave === 'WAVE' && rec.dataBytes + 44 === rec.size, `nagłówek WAV (${rec.name}, ${rec.size} B)`);
  check(rec.seconds > 1.5 && rec.seconds < 3, `długość nagrania ${rec.seconds.toFixed(2)} s`);
  check(rec.rms > 0.001, `nagranie nie jest ciszą (RMS ${rec.rms.toFixed(4)})`);

  // ---- Powrót z tła (jak iOS): wstrzymanie, odcięty mikrofon, cicha przerwa, przerwane nagrywanie ----
  const setVisibility = (state) => page.evaluate((st) => {
    Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => st });
    document.dispatchEvent(new Event('visibilitychange'));
  }, state);
  const trackId = () => page.evaluate(() => window.gitaraFx.engine.stream?.getAudioTracks()[0]?.id);
  const isRunning = () => page.evaluate(() => window.gitaraFx.engine.ctx?.state === 'running'
    && document.getElementById('state').textContent.startsWith('Działa'));

  // 1. System wstrzymał dźwięk; UI pokazuje „Wstrzymany”, powrót do karty wznawia.
  await page.evaluate(() => window.gitaraFx.engine.ctx.suspend());
  await page.waitForTimeout(1300);
  const paused = await page.textContent('#state');
  check(paused.startsWith('Wstrzymany') && (await page.textContent('#start')) === 'Wznów', `wstrzymanie widoczne („${paused}”)`);
  await setVisibility('hidden');
  await setVisibility('visible');
  await page.waitForFunction(() => window.gitaraFx.engine.ctx?.state === 'running', null, { timeout: 5000 });
  check(await isRunning(), 'wznowienie po powrocie do karty');

  // 2. iOS zakończył ślad mikrofonu w tle → po powrocie wejście otwiera się na nowo.
  const id1 = await trackId();
  await setVisibility('hidden');
  await page.evaluate(() => { const t = window.gitaraFx.engine.stream.getAudioTracks()[0]; t.stop(); t.dispatchEvent(new Event('ended')); });
  await setVisibility('visible');
  await page.waitForFunction((old) => {
    const e = window.gitaraFx.engine; const t = e.stream?.getAudioTracks()[0];
    return t && t.id !== old && t.readyState === 'live' && e.ctx?.state === 'running';
  }, id1, { timeout: 8000 });
  await page.waitForTimeout(1200);
  check(await isRunning(), 'mikrofon otwarty ponownie po zakończeniu śladu');
  check(await page.$eval('#meterIn', (e) => parseFloat(e.style.width)) > 1, 'wejście znów daje sygnał');

  // 3. Ciche odcięcie w trakcie nagrywania (sama cyfrowa cisza, bez zdarzenia) → strażnik restartuje,
  //    a nagranie zostaje zapisane.
  await page.click('#record');
  await page.waitForTimeout(800);
  const id2 = await trackId();
  await page.evaluate(() => window.gitaraFx.engine.stream.getAudioTracks()[0].stop());
  await page.waitForFunction((old) => {
    const t = window.gitaraFx.engine.stream?.getAudioTracks()[0];
    return t && t.id !== old && t.readyState === 'live';
  }, id2, { timeout: 15000 });
  await page.waitForFunction(() => window.gitaraFx.engine.ctx?.state === 'running', null, { timeout: 5000 });
  check(true, 'strażnik ciszy uruchomił wejście ponownie');
  check(!(await page.$eval('#recActions', (e) => e.hidden)), 'przerwane nagrywanie zapisane');
  const msg = await page.textContent('#message');
  check(msg.includes('Nagrywanie przerwane'), `komunikat o przerwanym nagraniu („${msg}”)`);
  const recSize = await page.evaluate(() => window.gitaraFx.recorder.blob.size);
  check(recSize > 44 + 48000, `przerwane nagranie ma dane (${recSize} B)`);

  await page.click('#freeze');
  if (process.argv[2]) {
    await page.waitForTimeout(300);
    await page.screenshot({ path: process.argv[2], fullPage: true });
  }

  await page.click('#start');
  check((await page.textContent('#state')) === 'Zatrzymany', 'stop dźwięku');

  // Ustawienia zapamiętane po odświeżeniu (FREEZE – nie).
  await page.reload();
  check(await page.$eval('#lofiOn', (e) => e.checked), 'włączony Lo-Fi zapamiętany');
  const mode = await page.evaluate(() => window.gitaraFx.values.ensMode);
  check(mode === 1, 'tryb Vibrato zapamiętany');
  check(await page.evaluate(() => window.gitaraFx.values.lofiFreeze) === 0, 'FREEZE wyłączony po odświeżeniu');

  check(errors.length === 0, `brak błędów w konsoli${errors.length ? ': ' + errors.join(' | ') : ''}`);
} catch (e) {
  failures++;
  console.log('BŁĄD: ' + e.message);
  if (errors.length) console.log('Konsola: ' + errors.join(' | '));
} finally {
  await browser.close();
  server.close();
}
if (failures) { console.log(`${failures} błędów`); process.exit(1); }
console.log('Wszystkie testy OK');
