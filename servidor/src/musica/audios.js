// Biblioteca de audios de Jivo: musica para bailar y relajarse, sonidos de
// animales y efectos. El robot los pide al servidor y los reproduce.
//
// Dos fuentes:
//  1. Audios PROPIOS generados por sintesis (composiciones.js): siempre estan.
//  2. Archivos WAV en servidor/audios/<categoria>/<id>.wav: para anadir musica
//     propia, de dominio publico o con licencia. Cualquier frecuencia y mono o
//     estereo (se convierte a 16 kHz mono). El titulo es el nombre del archivo.
//     Si un archivo tiene el mismo id que un audio sintetizado, lo sustituye.
//
// Categorias: bailar, relajarse, animales, efectos.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { COMPOSICIONES } from './composiciones.js';
import { aPcm16, RATE } from './sintesis.js';
import { Resampler } from '../resampler.js';

export const CARPETA = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..', 'audios');
const MAX_SEG = 90; // un audio mas largo se corta (el robot no se queda "secuestrado")

// cara: expresion del robot mientras suena (nombre de expressions.h)
const SINTETIZADOS = [
  { id: 'baile_robot', categoria: 'bailar', titulo: 'Baile del robot', cara: 'CELEBRATE' },
  { id: 'baile_saltarin', categoria: 'bailar', titulo: 'Baile saltarín', cara: 'CELEBRATE' },
  { id: 'calma_estrellas', categoria: 'relajarse', titulo: 'Estrellas tranquilas', cara: 'SLEEPING' },
  { id: 'calma_mar', categoria: 'relajarse', titulo: 'Olas del mar', cara: 'SLEEPING' },
  { id: 'vaca', categoria: 'animales', titulo: 'vaca', cara: 'SURPRISED' },
  { id: 'perro', categoria: 'animales', titulo: 'perro', cara: 'SURPRISED' },
  { id: 'gato', categoria: 'animales', titulo: 'gato', cara: 'SURPRISED' },
  { id: 'pajaro', categoria: 'animales', titulo: 'pájaro', cara: 'SURPRISED' },
  { id: 'pollito', categoria: 'animales', titulo: 'pollito', cara: 'SURPRISED' },
  { id: 'grillo', categoria: 'animales', titulo: 'grillo', cara: 'SURPRISED' },
  { id: 'rana', categoria: 'animales', titulo: 'rana', cara: 'SURPRISED' },
  { id: 'buho', categoria: 'animales', titulo: 'búho', cara: 'SURPRISED' },
  { id: 'abeja', categoria: 'animales', titulo: 'abeja', cara: 'SURPRISED' },
  { id: 'boing', categoria: 'efectos', titulo: 'boing', cara: 'SURPRISED' },
  { id: 'redoble', categoria: 'efectos', titulo: 'redoble de tambor', cara: 'SURPRISED' },
  { id: 'aplausos', categoria: 'efectos', titulo: 'aplausos', cara: 'CELEBRATE' },
  { id: 'laser', categoria: 'efectos', titulo: 'rayo láser', cara: 'SURPRISED' },
  { id: 'magia', categoria: 'efectos', titulo: 'magia', cara: 'LOVE' },
  { id: 'acierto', categoria: 'efectos', titulo: 'campanitas de acierto', cara: 'HAPPY' },
  { id: 'silbato', categoria: 'efectos', titulo: 'silbato', cara: 'SURPRISED' },
  { id: 'fanfarria', categoria: 'efectos', titulo: 'fanfarria de victoria', cara: 'CELEBRATE' },
];
const CARA_POR_CATEGORIA = { bailar: 'CELEBRATE', relajarse: 'SLEEPING', animales: 'SURPRISED', efectos: 'SURPRISED' };

let lista = null;
const cache = new Map(); // id -> Buffer PCM16LE 16 kHz

function archivos() {
  const out = [];
  if (!fs.existsSync(CARPETA)) return out;
  for (const categoria of Object.keys(CARA_POR_CATEGORIA)) {
    const dir = path.join(CARPETA, categoria);
    if (!fs.existsSync(dir)) continue;
    for (const f of fs.readdirSync(dir)) {
      if (!/\.wav$/i.test(f)) continue;
      const id = f.replace(/\.wav$/i, '').toLowerCase().replace(/[^a-z0-9_]+/g, '_');
      out.push({ id, categoria, titulo: f.replace(/\.wav$/i, '').replace(/[_-]+/g, ' '), cara: CARA_POR_CATEGORIA[categoria], archivo: path.join(dir, f) });
    }
  }
  return out;
}

export function biblioteca() {
  if (!lista) {
    const deArchivo = archivos();
    const ids = new Set(deArchivo.map((a) => a.id));
    lista = [...SINTETIZADOS.filter((a) => !ids.has(a.id)), ...deArchivo];
  }
  return lista;
}

export function audiosDe(categoria) {
  return biblioteca().filter((a) => a.categoria === categoria);
}

export function infoAudio(id) {
  return biblioteca().find((a) => a.id === id) || null;
}

// PCM16LE 16 kHz mono del audio (se genera o se lee una vez y se guarda).
export function pcmAudio(id) {
  if (cache.has(id)) return cache.get(id);
  const a = infoAudio(id);
  if (!a) return null;
  let pcm;
  if (a.archivo) pcm = leerWav(fs.readFileSync(a.archivo));
  else pcm = aPcm16(COMPOSICIONES[a.id](), a.categoria === 'relajarse' ? -21 : -17);
  if (pcm.length > MAX_SEG * RATE) pcm = pcm.subarray(0, MAX_SEG * RATE);
  const buf = Buffer.from(pcm.buffer, pcm.byteOffset, pcm.byteLength);
  cache.set(id, buf);
  return buf;
}

// Lee un WAV PCM de 8/16/24 bit (o float de 32), mono o estereo, a PCM16 16 kHz mono.
export function leerWav(b) {
  if (b.toString('ascii', 0, 4) !== 'RIFF' || b.toString('ascii', 8, 12) !== 'WAVE') throw new Error('no es un WAV');
  let off = 12;
  let fmt = null;
  while (off + 8 <= b.length) {
    const id = b.toString('ascii', off, off + 4);
    const size = b.readUInt32LE(off + 4);
    if (id === 'fmt ') fmt = { tipo: b.readUInt16LE(off + 8), canales: b.readUInt16LE(off + 10), rate: b.readUInt32LE(off + 12), bits: b.readUInt16LE(off + 22) };
    if (id === 'data') {
      if (!fmt) throw new Error('WAV sin formato');
      const datos = b.subarray(off + 8, Math.min(b.length, off + 8 + size));
      return aMono16k(datos, fmt);
    }
    off += 8 + size + (size & 1);
  }
  throw new Error('WAV sin datos');
}

function aMono16k(d, { tipo, canales, rate, bits }) {
  const bps = bits / 8;
  const n = Math.floor(d.length / (bps * canales));
  const mono = new Float32Array(n);
  const leer = (o) => {
    if (tipo === 3 && bits === 32) return d.readFloatLE(o) * 32767;
    if (bits === 16) return d.readInt16LE(o);
    if (bits === 24) return d.readIntLE(o, 3) / 256;
    if (bits === 8) return (d[o] - 128) * 256;
    if (bits === 32) return d.readInt32LE(o) / 65536;
    throw new Error(`WAV de ${bits} bit no soportado`);
  };
  for (let i = 0; i < n; i++) {
    let s = 0;
    for (let c = 0; c < canales; c++) s += leer((i * canales + c) * bps);
    mono[i] = s / canales;
  }
  const out = rate === RATE ? mono : new Resampler(rate, RATE).process(mono);
  const pcm = new Int16Array(out.length);
  for (let i = 0; i < out.length; i++) pcm[i] = Math.max(-32768, Math.min(32767, Math.round(out[i])));
  return pcm;
}
