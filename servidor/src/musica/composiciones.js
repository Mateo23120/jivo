// Musica, sonidos de animales y efectos ORIGINALES de Jivo, generados por
// sintesis (ver sintesis.js). Cada funcion devuelve una pista Float32 a 16 kHz.
//
// El altavoz del robot es pequeno (corta por debajo de ~350 Hz): los bajos van
// con armonicos (onda cuadrada o sierra) para que se oigan, y la melodia en el
// registro medio.
import { RATE, azar, midi, pista, nota, ruido, biquad, mezclar, fundido } from './sintesis.js';

const pb = (f, q) => (x) => biquad(x, 'pasabanda', f, q);
const pa = (f) => (x) => biquad(x, 'pasaaltos', f);

// --------------------------- Percusion ---------------------------------------
function bombo(b, t) {
  nota(b, t, 0.09, (x) => 260 * Math.exp(-x * 18) + 110, { onda: 'seno', vol: 0.55, env: { a: 0.001, d: 0.1, s: 0, r: 0.02 } });
  ruido(b, t, 0.01, { vol: 0.15, filtro: pb(2500, 1) });
}
function caja(b, t, rnd) {
  ruido(b, t, 0.11, { vol: 0.35, rnd, env: { a: 0.001, d: 0.12, s: 0, r: 0.02 }, filtro: pb(1800, 0.8) });
  nota(b, t, 0.05, 330, { onda: 'triangulo', vol: 0.15, env: { a: 0.001, d: 0.06, s: 0, r: 0.01 } });
}
function platillo(b, t, rnd, dur = 0.035, vol = 0.12) {
  ruido(b, t, dur, { vol, rnd, env: { a: 0.001, d: dur, s: 0, r: 0.01 }, filtro: pa(6000) });
}

// Acordes como notas MIDI (triadas)
const ACORDE = {
  C: [60, 64, 67], G: [55, 59, 62], Am: [57, 60, 64], F: [53, 57, 60],
  Em: [52, 55, 59], D: [50, 54, 57], Dm: [50, 53, 57],
};

// Pista de baile generica: progresion, tempo, timbres y semilla para la melodia.
function baile({ bpm, prog, compases, semilla, lead = 'cuadrada', arpegio = false }) {
  const beat = 60 / bpm;
  const dur = compases * 4 * beat + 1.2;
  const b = pista(dur);
  const rnd = azar(semilla);
  const rndR = azar(semilla + 1);
  const escala = [0, 2, 4, 7, 9, 12, 14, 16]; // pentatonica mayor (relativa a la tonica del acorde)
  for (let c = 0; c < compases; c++) {
    const t0 = c * 4 * beat;
    const acorde = ACORDE[prog[c % prog.length]];
    const raiz = acorde[0];
    const intro = c < 4;
    const pausa = c >= compases - 4 && c < compases - 2; // "breakdown" antes del final
    for (let k = 0; k < 4; k++) {
      const t = t0 + k * beat;
      if (!pausa) bombo(b, t);
      if (!pausa && (k === 1 || k === 3)) caja(b, t, rndR);
      platillo(b, t + beat / 2, rndR);
      // bajo en corcheas, una octava abajo de la raiz
      if (!pausa) for (let h = 0; h < 2; h++) nota(b, t + (h * beat) / 2, beat * 0.4, midi(raiz - 12 + (h ? 12 : 0)), { onda: 'cuadrada', vol: 0.11, env: { a: 0.003, d: 0.05, s: 0.6, r: 0.03 } });
      // acordes "stab" a contratiempo
      for (const n of acorde) nota(b, t + beat / 2, beat * 0.22, midi(n + 12), { onda: 'pulso', vol: 0.035, env: { a: 0.002, d: 0.05, s: 0.5, r: 0.04 } });
      if (arpegio && !intro) for (let h = 0; h < 4; h++) nota(b, t + (h * beat) / 4, beat * 0.18, midi(acorde[h % 3] + 24), { onda: 'triangulo', vol: 0.05, env: { a: 0.002, d: 0.05, s: 0.3, r: 0.03 } });
    }
    // melodia (desde el compas 5): corcheas sobre la pentatonica, con silencios
    if (!intro) {
      for (let k = 0; k < 8; k++) {
        if (rnd() < 0.22) continue;
        const grado = escala[Math.floor(rnd() * escala.length)];
        const larga = k % 4 === 3 && rnd() < 0.5;
        nota(b, t0 + (k * beat) / 2, beat * (larga ? 0.9 : 0.42), midi(raiz + 12 + grado), {
          onda: lead, vol: 0.13, vib: 0.006, env: { a: 0.004, d: 0.08, s: 0.65, r: 0.05 },
        });
      }
    }
  }
  // final: acorde de tonica largo
  const fin = compases * 4 * beat;
  for (const n of ACORDE[prog[0]]) nota(b, fin, 0.8, midi(n + 12), { onda: 'cuadrada', vol: 0.06, env: { a: 0.005, d: 0.2, s: 0.5, r: 0.3 } });
  bombo(b, fin);
  platillo(b, fin, rndR, 0.6, 0.12);
  return fundido(b, 0.01, 0.3);
}

// Musica tranquila: acordes suaves (pad) y un arpegio de campanitas.
function calma({ prog, segPorAcorde, vueltas, semilla, olas = false }) {
  const dur = prog.length * segPorAcorde * vueltas + 3;
  const b = pista(dur);
  const rnd = azar(semilla);
  const ACORDES7 = { Cmaj7: [60, 64, 67, 71], Am7: [57, 60, 64, 67], Fmaj7: [53, 57, 60, 64], G6: [55, 59, 62, 64], Em7: [52, 55, 59, 62], Dm7: [50, 53, 57, 60] };
  let t = 0.5;
  for (let v = 0; v < vueltas; v++) {
    for (const nombre of prog) {
      const notas = ACORDES7[nombre];
      for (const n of notas) {
        for (const det of [-0.003, 0.003]) {
          nota(b, t, segPorAcorde, midi(n) * (1 + det), { onda: 'seno', vol: 0.05, env: { a: 1.2, d: 0.5, s: 0.8, r: 1.6 }, armonicos: [1, 0.3, 0.12] });
        }
      }
      // campanitas: notas del acorde una octava arriba, ritmo tranquilo
      const pasos = Math.round(segPorAcorde / 0.75);
      for (let k = 0; k < pasos; k++) {
        if (rnd() < 0.3) continue;
        const n = notas[Math.floor(rnd() * notas.length)] + 12;
        nota(b, t + k * 0.75, 0.05, midi(n), { vol: 0.07, env: { a: 0.004, d: 1.4, s: 0, r: 0.4 }, armonicos: [1, 0, 0.25, 0, 0.1] });
      }
      t += segPorAcorde;
    }
  }
  if (olas) {
    // olas del mar: ruido suave que crece y se retira cada ~7 s
    const r = azar(semilla + 9);
    const tmp = new Float32Array(b.length);
    for (let i = 0; i < tmp.length; i++) {
      const s = i / RATE;
      const ola = Math.pow(Math.max(0, Math.sin((2 * Math.PI * s) / 7.3)), 2);
      tmp[i] = (r() * 2 - 1) * (0.02 + 0.09 * ola);
    }
    mezclar(b, biquad(biquad(tmp, 'pasabajos', 1400), 'pasaaltos', 300));
  }
  return fundido(b, 1.5, 2.5);
}

// ------------------------------ Animales -------------------------------------
function vaca() {
  const b = pista(2.2);
  const s = pista(2.2);
  nota(s, 0.1, 1.5, (t) => 125 - 18 * t + 6 * Math.sin(t * 6), { onda: 'sierra', vol: 0.5, env: { a: 0.15, d: 0.3, s: 0.8, r: 0.4 } });
  mezclar(b, biquad(s, 'pasabanda', (t) => 520 + 300 * Math.min(1, t / 0.4), 2.2), 0, 1.6);
  mezclar(b, biquad(s, 'pasabanda', 1100, 4), 0, 0.5);
  return fundido(b);
}
function perro() {
  const b = pista(1.4);
  for (const t0 of [0.08, 0.42, 0.85]) {
    const s = pista(0.3);
    nota(s, 0, 0.13, (t) => 520 - 900 * t, { onda: 'sierra', vol: 0.6, env: { a: 0.004, d: 0.06, s: 0.6, r: 0.06 } });
    ruido(s, 0, 0.12, { vol: 0.25, rnd: azar(3), env: { a: 0.002, d: 0.1, s: 0.3, r: 0.04 } });
    mezclar(b, biquad(s, 'pasabanda', 1000, 1.3), t0, 1.4);
  }
  return fundido(b);
}
function gato() {
  const b = pista(1.4);
  const s = pista(1.4);
  nota(s, 0.1, 0.9, (t) => 480 + 220 * Math.sin(Math.PI * Math.min(1, t / 0.9)) - 60 * t, { onda: 'sierra', vol: 0.5, vib: 0.01, env: { a: 0.06, d: 0.2, s: 0.8, r: 0.25 } });
  // formante que va de "i" a "a" y a "u": miau
  mezclar(b, biquad(s, 'pasabanda', (t) => (t < 0.35 ? 2300 - 2400 * (t - 0.1) : t < 0.7 ? 1100 : 1100 - 900 * (t - 0.7)), 3), 0, 1.5);
  return fundido(b);
}
function pajaro() {
  const b = pista(2.2);
  const rnd = azar(11);
  let t = 0.1;
  for (let i = 0; i < 9; i++) {
    const f0 = 2600 + rnd() * 900;
    nota(b, t, 0.07, (x) => f0 + 1600 * x / 0.07, { vol: 0.3, env: { a: 0.005, d: 0.03, s: 0.7, r: 0.02 } });
    t += i === 3 || i === 6 ? 0.35 : 0.11;
  }
  return fundido(b);
}
function pollito() {
  const b = pista(1.8);
  for (const t of [0.1, 0.45, 0.8, 1.15]) nota(b, t, 0.14, (x) => 3200 - 1300 * x / 0.14, { onda: 'triangulo', vol: 0.3, env: { a: 0.01, d: 0.05, s: 0.8, r: 0.03 } });
  return fundido(b);
}
function grillo() {
  const b = pista(2.5);
  for (let g = 0; g < 5; g++) for (let p = 0; p < 4; p++) nota(b, 0.1 + g * 0.48 + p * 0.035, 0.02, 4600, { vol: 0.25, env: { a: 0.002, d: 0.01, s: 0.6, r: 0.006 } });
  return fundido(b);
}
function rana() {
  const b = pista(1.8);
  for (const t0 of [0.1, 0.7]) {
    const s = pista(0.5);
    for (let k = 0; k < 18; k++) nota(s, k * 0.018, 0.006, 380, { onda: 'sierra', vol: 0.5, env: { a: 0.001, d: 0.012, s: 0, r: 0.004 } });
    mezclar(b, biquad(s, 'pasabanda', 800, 2), t0, 1.5);
  }
  return fundido(b);
}
function buho() {
  const b = pista(2.4);
  for (const [t, d] of [[0.1, 0.35], [0.7, 0.9]]) {
    nota(b, t, d, (x) => 420 - 30 * x, { vol: 0.4, env: { a: 0.08, d: 0.1, s: 0.9, r: 0.2 }, armonicos: [1, 0.15] });
    ruido(b, t, d, { vol: 0.03, rnd: azar(5), env: { a: 0.08, d: 0.1, s: 0.9, r: 0.2 }, filtro: pb(420, 3) });
  }
  return fundido(b);
}
function abeja() {
  const b = pista(2.2);
  const s = pista(2.2);
  nota(s, 0.05, 2, (t) => 235 + 12 * Math.sin(t * 9) + 6 * Math.sin(t * 23), { onda: 'sierra', vol: 0.5, env: { a: 0.2, d: 0.2, s: 0.9, r: 0.3 } });
  for (let i = 0; i < s.length; i++) s[i] *= 0.7 + 0.3 * Math.sin((2 * Math.PI * i * 3.1) / RATE);
  mezclar(b, biquad(s, 'pasabanda', 1200, 0.9));
  return fundido(b);
}

// ------------------------------- Efectos -------------------------------------
function boing() {
  const b = pista(1.0);
  nota(b, 0.02, 0.7, (t) => 220 + 380 * (1 - Math.exp(-t * 6)) + 90 * Math.exp(-t * 3) * Math.sin(2 * Math.PI * 14 * t), { onda: 'triangulo', vol: 0.5, env: { a: 0.005, d: 0.6, s: 0.1, r: 0.15 } });
  return fundido(b);
}
function redoble() {
  const b = pista(3.0);
  const rnd = azar(21);
  let t = 0.05, paso = 0.09;
  while (t < 1.7) {
    ruido(b, t, 0.05, { vol: 0.12 + 0.2 * (t / 1.7), rnd, env: { a: 0.001, d: 0.05, s: 0, r: 0.01 }, filtro: pb(1800, 0.8) });
    t += paso;
    paso = Math.max(0.035, paso * 0.96);
  }
  bombo(b, 1.75);
  ruido(b, 1.75, 1.0, { vol: 0.4, rnd, env: { a: 0.002, d: 1.1, s: 0, r: 0.1 }, filtro: pa(4500) });
  return fundido(b);
}
function aplausos() {
  const b = pista(2.8);
  const rnd = azar(33);
  for (let i = 0; i < 170; i++) {
    const t = 0.05 + rnd() * 2.4;
    const fuerza = Math.sin((Math.PI * t) / 2.6);
    ruido(b, t, 0.012, { vol: 0.2 * fuerza, rnd, env: { a: 0.001, d: 0.015, s: 0, r: 0.005 }, filtro: pb(1200 + rnd() * 1500, 1.2) });
  }
  return fundido(b);
}
function laser() {
  const b = pista(1.3);
  for (const t of [0.05, 0.45, 0.85]) nota(b, t, 0.3, (x) => 2400 * Math.exp(-x * 7) + 180, { onda: 'cuadrada', vol: 0.2, env: { a: 0.002, d: 0.3, s: 0.2, r: 0.05 } });
  return fundido(b);
}
function magia() {
  const b = pista(2.0);
  const rnd = azar(44);
  [72, 76, 79, 84, 88, 91, 96].forEach((n, i) => nota(b, 0.05 + i * 0.09, 0.05, midi(n), { vol: 0.2, env: { a: 0.003, d: 0.9, s: 0, r: 0.3 }, armonicos: [1, 0, 0.3] }));
  for (let i = 0; i < 40; i++) nota(b, 0.1 + rnd() * 1.3, 0.02, 3000 + rnd() * 3000, { vol: 0.05, env: { a: 0.002, d: 0.08, s: 0, r: 0.02 } });
  return fundido(b);
}
function acierto() {
  const b = pista(1.2);
  nota(b, 0.03, 0.05, midi(88), { vol: 0.4, env: { a: 0.003, d: 0.5, s: 0, r: 0.2 }, armonicos: [1, 0, 0.3] });
  nota(b, 0.18, 0.05, midi(93), { vol: 0.4, env: { a: 0.003, d: 0.8, s: 0, r: 0.3 }, armonicos: [1, 0, 0.3] });
  return fundido(b);
}
function silbato() {
  const b = pista(1.5);
  nota(b, 0.05, 1.2, (t) => (t < 0.6 ? 600 + 2000 * t : 1800 - 1800 * (t - 0.6)), { vol: 0.35, vib: 0.02, vibHz: 7, env: { a: 0.03, d: 0.1, s: 0.9, r: 0.1 } });
  return fundido(b);
}
function fanfarria() {
  const b = pista(2.4);
  const s = pista(2.4);
  const notas = [[0.05, 0.12, 67], [0.2, 0.12, 67], [0.35, 0.12, 67], [0.5, 1.2, 72]];
  for (const [t, d, n] of notas) for (const k of [0, 4, 7]) nota(s, t, d, midi(n + k - (k ? 12 : 0)), { onda: 'sierra', vol: 0.18, vib: t > 0.4 ? 0.008 : 0, env: { a: 0.02, d: 0.1, s: 0.8, r: 0.15 } });
  mezclar(b, biquad(s, 'pasabajos', 2500));
  return fundido(b);
}

export const COMPOSICIONES = {
  baile_robot: () => baile({ bpm: 120, prog: ['C', 'G', 'Am', 'F'], compases: 16, semilla: 3 }),
  baile_saltarin: () => baile({ bpm: 132, prog: ['G', 'Em', 'C', 'D'], compases: 16, semilla: 8, lead: 'triangulo', arpegio: true }),
  calma_estrellas: () => calma({ prog: ['Cmaj7', 'Am7', 'Fmaj7', 'G6'], segPorAcorde: 4, vueltas: 3, semilla: 5 }),
  calma_mar: () => calma({ prog: ['Fmaj7', 'Em7', 'Dm7', 'Cmaj7'], segPorAcorde: 5, vueltas: 2, semilla: 12, olas: true }),
  vaca, perro, gato, pajaro, pollito, grillo, rana, buho, abeja,
  boing, redoble, aplausos, laser, magia, acierto, silbato, fanfarria,
};
