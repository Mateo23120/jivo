// Sintesis de audio sencilla para crear musica y efectos PROPIOS de Jivo
// (sin grabaciones ni samples de terceros). Todo a 16 kHz mono, como el robot.
export const RATE = 16000;

// Generador pseudoaleatorio con semilla: el mismo audio cada vez.
export function azar(semilla = 1) {
  let a = semilla >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

export const midi = (n) => 440 * 2 ** ((n - 69) / 12);
export const pista = (seg) => new Float32Array(Math.ceil(seg * RATE));

// Formas de onda (fase en ciclos, 0..1)
const ONDAS = {
  seno: (p) => Math.sin(2 * Math.PI * p),
  triangulo: (p) => 1 - 4 * Math.abs(((p + 0.25) % 1) - 0.5),
  cuadrada: (p) => (p % 1 < 0.5 ? 1 : -1),
  pulso: (p) => (p % 1 < 0.25 ? 1 : -1),
  sierra: (p) => 2 * (p % 1) - 1,
};

// Envolvente ADSR (segundos). dur = tiempo con la nota pulsada.
export function adsr(t, dur, { a = 0.005, d = 0.08, s = 0.7, r = 0.08 } = {}) {
  if (t < 0) return 0;
  if (t < a) return t / a;
  if (t < a + d) return 1 - ((1 - s) * (t - a)) / d;
  if (t < dur) return s;
  if (t < dur + r) return s * (1 - (t - dur) / r);
  return 0;
}

// Suma una nota a la pista. freq: Hz o funcion (t) => Hz. Devuelve la pista.
export function nota(b, t0, dur, freq, { onda = 'seno', vol = 0.3, env = {}, vib = 0, vibHz = 5.5, armonicos = null } = {}) {
  const f = typeof freq === 'function' ? freq : () => freq;
  const w = ONDAS[onda];
  const r = env.r ?? 0.08;
  const i0 = Math.max(0, Math.floor(t0 * RATE));
  const i1 = Math.min(b.length, Math.ceil((t0 + dur + r) * RATE));
  let fase = 0;
  for (let i = i0; i < i1; i++) {
    const t = i / RATE - t0;
    const hz = f(t) * (1 + vib * Math.sin(2 * Math.PI * vibHz * t));
    fase += hz / RATE;
    let v;
    if (armonicos) {
      v = 0;
      for (let k = 0; k < armonicos.length; k++) v += armonicos[k] * Math.sin(2 * Math.PI * fase * (k + 1));
    } else v = w(fase);
    b[i] += v * vol * adsr(t, dur, env);
  }
  return b;
}

// Ruido con envolvente (para percusion, viento, aplausos...).
export function ruido(b, t0, dur, { vol = 0.3, env = { a: 0.001, d: 0.05, s: 0, r: 0.01 }, rnd = azar(7), filtro = null } = {}) {
  const r = env.r ?? 0.01;
  const i0 = Math.max(0, Math.floor(t0 * RATE));
  const i1 = Math.min(b.length, Math.ceil((t0 + dur + r) * RATE));
  const tmp = new Float32Array(i1 - i0);
  for (let i = 0; i < tmp.length; i++) tmp[i] = (rnd() * 2 - 1) * adsr(i / RATE, dur, env);
  const out = filtro ? filtro(tmp) : tmp;
  for (let i = 0; i < out.length; i++) b[i0 + i] += out[i] * vol;
  return b;
}

// Filtro biquad (RBJ). tipo: 'pasabajos' | 'pasaaltos' | 'pasabanda'. fc puede ser funcion (t) => Hz.
export function biquad(x, tipo, fc, q = 0.707) {
  const y = new Float32Array(x.length);
  let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  const fn = typeof fc === 'function' ? fc : () => fc;
  let c = null;
  for (let i = 0; i < x.length; i++) {
    if (i % 32 === 0) c = coef(tipo, Math.min(fn(i / RATE), RATE * 0.45), q);
    const v = c.b0 * x[i] + c.b1 * x1 + c.b2 * x2 - c.a1 * y1 - c.a2 * y2;
    x2 = x1; x1 = x[i]; y2 = y1; y1 = v;
    y[i] = v;
  }
  return y;
}

function coef(tipo, fc, q) {
  const w = (2 * Math.PI * fc) / RATE;
  const cw = Math.cos(w), al = Math.sin(w) / (2 * q);
  let b0, b1, b2;
  if (tipo === 'pasabajos') { b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = b0; }
  else if (tipo === 'pasaaltos') { b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; }
  else { b0 = al; b1 = 0; b2 = -al; }
  const a0 = 1 + al;
  return { b0: b0 / a0, b1: b1 / a0, b2: b2 / a0, a1: (-2 * cw) / a0, a2: (1 - al) / a0 };
}

// Copia src en b a partir de t0 (s), con ganancia.
export function mezclar(b, src, t0 = 0, vol = 1) {
  const i0 = Math.floor(t0 * RATE);
  for (let i = 0; i < src.length && i0 + i < b.length; i++) if (i0 + i >= 0) b[i0 + i] += src[i] * vol;
  return b;
}

// Fundido de entrada y salida (s).
export function fundido(b, entrada = 0.02, salida = 0.05) {
  const ni = Math.floor(entrada * RATE), no = Math.floor(salida * RATE);
  for (let i = 0; i < ni && i < b.length; i++) b[i] *= i / ni;
  for (let i = 0; i < no && i < b.length; i++) b[b.length - 1 - i] *= i / no;
  return b;
}

// Iguala el volumen percibido (RMS objetivo en dBFS) sin pasar del pico, y
// convierte a PCM16. Asi un efecto no suena mucho mas fuerte que la musica.
export function aPcm16(b, rmsDb = -17, pico = 0.9) {
  let max = 1e-9;
  let e = 0;
  for (const v of b) {
    max = Math.max(max, Math.abs(v));
    e += v * v;
  }
  const rms = Math.sqrt(e / Math.max(1, b.length)) || 1e-9;
  const k = Math.min((pico * 32767) / max, (10 ** (rmsDb / 20) * 32767) / rms);
  const out = new Int16Array(b.length);
  for (let i = 0; i < b.length; i++) out[i] = Math.max(-32768, Math.min(32767, Math.round(b[i] * k)));
  return out;
}
