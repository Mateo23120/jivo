// Motor de actividades: lleva la actividad en curso de un robot (puntos,
// preguntas y respuestas, ronda, dificultad). La IA lo usa con tres funciones
// (empezar_actividad, anotar_respuesta, terminar_actividad) y recibe a cambio
// un texto corto con el estado y lo que toca hacer.
//
// Dificultad: nivel 1 a 5. Tres aciertos seguidos -> sube; dos fallos seguidos -> baja.
// El nivel de cada actividad se recuerda para la proxima vez (mientras dure la memoria).
import { actividad } from './catalogo.js';
import { audiosDe } from '../musica/audios.js';

const NIVEL_MIN = 1;
const NIVEL_MAX = 5;
const SUBE_TRAS = 3;
const BAJA_TRAS = 2;
const MAX_HISTORIAL = 12;

export class Actividades {
  constructor() {
    this.actual = null; // { id, nombre, puntos, preguntas, ronda, rondas, nivel, racha, fallos, historial, desde }
    this.niveles = {}; // id -> ultimo nivel usado
    this.hechas = []; // ultimas actividades terminadas (para variar)
  }

  // Empieza una actividad. Si habia otra, se cierra (el nino puede cambiar cuando quiera).
  empezar(id, nivel) {
    const a = actividad(id);
    if (!a) return { ok: false, texto: `No existe la actividad "${id}". Elige una del catálogo.` };
    const previa = this.actual ? this.terminar('cambio de actividad').texto : '';
    const n = clampNivel(Number.isFinite(nivel) ? nivel : this.niveles[id] ?? 1);
    this.actual = {
      id: a.id,
      nombre: a.nombre,
      puntua: !!a.puntos,
      puntos: 0,
      preguntas: 0,
      ronda: 0,
      rondas: a.rondas || 5,
      nivel: n,
      racha: 0,
      fallos: 0,
      historial: [],
      desde: Date.now(),
    };
    const audios = (a.audios || []).flatMap((c) => audiosDe(c)).map((x) => `${x.id} (${x.titulo})`);
    const partes = [
      previa && `(${previa})`,
      `Empieza: ${a.nombre}. Nivel de dificultad ${n} de ${NIVEL_MAX}. Dura unas ${this.actual.rondas} ${a.puntos ? 'preguntas' : 'partes'}.`,
      `Reglas: ${a.reglas}`,
      audios.length && `Audios que puedes usar con reproducir_audio: ${audios.join(', ')}.`,
      'Empieza ya, sin preguntar si quiere empezar.',
    ];
    return { ok: true, texto: partes.filter(Boolean).join(' ') };
  }

  // Anota la respuesta del nino a una pregunta del juego.
  anotar({ correcta, pregunta = '', respuesta = '' } = {}) {
    const a = this.actual;
    if (!a) return { ok: false, texto: 'No hay ninguna actividad en curso. Usa empezar_actividad primero.' };
    const ok = correcta === true;
    a.preguntas += 1;
    a.ronda += 1;
    if (ok) {
      a.puntos += 1;
      a.racha += 1;
      a.fallos = 0;
    } else {
      a.fallos += 1;
      a.racha = 0;
    }
    a.historial.push({ pregunta: String(pregunta).slice(0, 160), respuesta: String(respuesta).slice(0, 80), correcta: ok });
    if (a.historial.length > MAX_HISTORIAL) a.historial.shift();

    let cambio = '';
    if (a.racha >= SUBE_TRAS && a.nivel < NIVEL_MAX) {
      a.nivel += 1;
      a.racha = 0;
      cambio = `¡Va muy bien! Sube la dificultad: ahora nivel ${a.nivel}. Díselo con alegría ("¡Subimos de nivel!").`;
    } else if (a.fallos >= BAJA_TRAS && a.nivel > NIVEL_MIN) {
      a.nivel -= 1;
      a.fallos = 0;
      cambio = `Le está costando: baja la dificultad a nivel ${a.nivel}, sin decirle que es más fácil; anímalo.`;
    }
    this.niveles[a.id] = a.nivel;

    const partes = [`Anotado. Puntos: ${a.puntos} de ${a.preguntas}. Ronda ${a.ronda} de ${a.rondas}. Nivel ${a.nivel}.`, cambio];
    if (a.racha === 2 && !cambio) partes.push('Lleva dos seguidas: felicítalo por la racha.');
    if (a.ronda >= a.rondas) {
      partes.push(
        'Era la última ronda: en tu próxima respuesta di el resultado final, felicítalo por su esfuerzo, ' +
          (a.puntos * 2 >= a.preguntas ? 'llama a celebrar, ' : '') +
          'llama a terminar_actividad y pregúntale si quiere jugar otra vez o hacer otra cosa.',
      );
    }
    return { ok: true, texto: partes.filter(Boolean).join(' ') };
  }

  // Termina la actividad en curso y devuelve el resumen.
  terminar(motivo = '') {
    const a = this.actual;
    if (!a) return { ok: true, texto: 'No había ninguna actividad en curso.' };
    this.actual = null;
    this.niveles[a.id] = a.nivel;
    this.hechas.unshift(a.id);
    this.hechas = this.hechas.slice(0, 5);
    const res = a.puntua && a.preguntas ? `${a.puntos} de ${a.preguntas} aciertos, nivel ${a.nivel}` : 'sin puntos';
    return { ok: true, texto: `Terminada: ${a.nombre} (${res}${motivo ? `, ${motivo}` : ''}).`, resultado: { ...a } };
  }

  // Una linea con lo que esta pasando, para retomar la charla si la sesion se reabre.
  contexto() {
    const a = this.actual;
    const lineas = [];
    if (a) {
      lineas.push(
        `Actividad en curso: ${a.nombre} (${a.id}). Ronda ${a.ronda} de ${a.rondas}, nivel ${a.nivel}` +
          (a.puntua ? `, ${a.puntos} de ${a.preguntas} aciertos.` : '.'),
      );
      const ult = a.historial.slice(-3).map((h) => `"${h.pregunta}" -> "${h.respuesta}" (${h.correcta ? 'bien' : 'mal'})`);
      if (ult.length) lineas.push(`Últimas preguntas: ${ult.join('; ')}.`);
    }
    if (this.hechas.length) lineas.push(`Actividades recientes (para variar): ${this.hechas.join(', ')}.`);
    return lineas.join(' ');
  }
}

function clampNivel(n) {
  return Math.max(NIVEL_MIN, Math.min(NIVEL_MAX, Math.round(n) || 1));
}
