import test from 'node:test';
import assert from 'node:assert/strict';
import { Resampler } from '../src/resampler.js';

function sine(hz, rate, n, amp = 10000) {
  return Int16Array.from({ length: n }, (_, i) => Math.round(amp * Math.sin((2 * Math.PI * hz * i) / rate)));
}
function rms(a, from = 0) {
  let s = 0;
  for (let i = from; i < a.length; i++) s += a[i] * a[i];
  return Math.sqrt(s / (a.length - from));
}
function zeroCrossings(a, from = 0) {
  let z = 0;
  for (let i = from + 1; i < a.length; i++) if (a[i - 1] < 0 !== a[i] < 0) z++;
  return z;
}

test('16k -> 24k conserva frecuencia, nivel y numero de muestras (en trozos)', () => {
  const r = new Resampler(16000, 24000);
  const x = sine(1000, 16000, 16000);
  const parts = [];
  for (let i = 0; i < x.length; i += 320) parts.push(r.process(x.subarray(i, i + 320)));
  const y = Int16Array.from(parts.flatMap((p) => [...p]));
  assert.ok(Math.abs(y.length - 24000) <= 32, `longitud ${y.length}`);
  const skip = 200;
  // 1 kHz durante ~1 s -> ~2000 cruces por cero
  const z = zeroCrossings(y, skip) * (24000 / (y.length - skip));
  assert.ok(Math.abs(z - 2000) < 20, `cruces ${z}`);
  assert.ok(Math.abs(rms(y, skip) - rms(x)) / rms(x) < 0.03, 'nivel');
});

test('24k -> 16k atenua lo que no cabe (10 kHz) y conserva la voz (1 kHz)', () => {
  const keep = new Resampler(24000, 16000).process(sine(1000, 24000, 24000));
  const cut = new Resampler(24000, 16000).process(sine(10000, 24000, 24000));
  assert.ok(Math.abs(keep.length - 16000) <= 32);
  assert.ok(rms(keep, 100) > 6500, `1 kHz rms ${rms(keep, 100)}`);
  assert.ok(rms(cut, 100) < 300, `10 kHz rms ${rms(cut, 100)} (deberia estar filtrado)`);
});
