// Una conversacion: un robot conectado <-> una sesion de OpenAI Realtime.
//
// Protocolo con el robot (WebSocket):
//   robot -> servidor
//     texto  {"type":"hello","time":"...","alarms":"..."}   abre la sesion de IA
//     binario PCM16LE 16 kHz mono                          voz del nino
//     texto  {"type":"end"}                                 el nino termino de hablar
//     texto  {"type":"cancel","played_ms":N}               cortar (played_ms: lo que sono; recorta la respuesta)
//     texto  {"type":"tool_result","id":"...","result":"..."}
//     texto  {"type":"music","id":"..."}                    pide un audio de la biblioteca (tras reproducir_audio)
//   servidor -> robot
//     texto  {"type":"ready"}
//     binario PCM16LE 16 kHz mono                          voz de Jivo
//     texto  {"type":"heard","text":"..."} / {"type":"said","text":"..."}
//     texto  {"type":"tool","id":"...","name":"...","args":{...}}
//     texto  {"type":"done","status":"completed|cancelled|failed"}
//     texto  {"type":"stop"}                                 corta ya el audio (moderacion, o no se oyo ninguna palabra)
//     texto  {"type":"error","code":"limite|servidor|vacio|..."}
//     texto  {"type":"music_start","id","face","ms"} + binario PCM16 16 kHz + {"type":"music_end","status"}
import crypto from 'node:crypto';
import WebSocket from 'ws';
import { buildInstructions, TOOLS } from './prompt.js';
import { Resampler, bytesToPcm, pcmToBytes } from './resampler.js';
import { moderate } from './moderation.js';
import { Actividades } from './actividades/motor.js';
import { infoAudio, pcmAudio } from './musica/audios.js';

const ROBOT_RATE = 16000;
const AI_RATE = 24000;
// Funciones que resuelve el servidor (no van al robot)
const SERVER_TOOLS = new Set(['empezar_actividad', 'anotar_respuesta', 'terminar_actividad']);
const MUSIC_CHUNK = ROBOT_RATE; // 1 s de audio por envio (en muestras)
const MUSIC_AHEAD_MS = 4000; // se envian 4 s de golpe y luego al doble de tiempo real
// Errores de OpenAI que no afectan a la conversacion
const BENIGN = new Set(['response_cancel_not_active', 'input_audio_buffer_commit_empty']);

export function openOpenAi(cfg, deviceId) {
  const url = `${cfg.realtimeUrl}?model=${encodeURIComponent(cfg.model)}`;
  return new WebSocket(url, {
    headers: {
      Authorization: `Bearer ${cfg.apiKey}`,
      // identificador estable y anonimo del robot (sin datos del nino)
      'OpenAI-Safety-Identifier': crypto.createHash('sha256').update(deviceId).digest('hex').slice(0, 32),
    },
  });
}

// Probabilidad media por token de la transcripcion (0..1), o null si OpenAI no la da.
export function confianza(logprobs) {
  if (!Array.isArray(logprobs) || !logprobs.length) return null;
  const m = logprobs.reduce((s, x) => s + (Number(x.logprob) || 0), 0) / logprobs.length;
  return Math.exp(m);
}

export class Relay {
  constructor(robot, deviceId, cfg, { connect = openOpenAi, log = console.log, memory = { items: [], at: 0 } } = {}) {
    this.robot = robot;
    this.id = deviceId;
    this.cfg = cfg;
    this.connect = connect;
    this.log = (...a) => log(`[${deviceId}]`, ...a);
    this.ai = null;
    this.ready = false;
    this.pending = []; // audio recibido antes de que la sesion este lista
    this.up = new Resampler(ROBOT_RATE, AI_RATE);
    this.down = new Resampler(AI_RATE, ROBOT_RATE);
    this.turnMs = 0;
    this.responding = false;
    this.audioItem = null; // ultima respuesta con voz: para recortarla si el nino interrumpe
    this.audioItemMs = 0;
    this.said = '';
    this.toolWaits = new Map(); // id -> resolve
    this.memory = memory; // { items: [{ role, text }], at } compartida entre sesiones del mismo robot
    if (!memory.actividades) memory.actividades = new Actividades(); // puntos, rondas y nivel: tambien sobreviven a una sesion nueva
    this.music = null; // audio que se esta enviando al robot
    this.lastSaid = null;
    this.closed = false;
    this.startedAt = Date.now();
    this.touch();

    robot.on('message', (data, isBinary) => this.onRobot(data, isBinary));
    robot.on('close', () => this.close('robot desconectado'));
    robot.on('error', () => this.close('error del robot'));
    this.timer = setInterval(() => this.checkTimeouts(), 5000);
  }

  // ------------------------------------------------------------------ robot
  sendRobot(obj) {
    if (this.robot.readyState === WebSocket.OPEN) this.robot.send(JSON.stringify(obj));
  }

  touch() {
    this.lastUse = Date.now();
  }

  onRobot(data, isBinary) {
    this.touch();
    if (isBinary) return this.onRobotAudio(data);
    let m;
    try {
      m = JSON.parse(data.toString());
    } catch {
      return this.sendRobot({ type: 'error', code: 'json' });
    }
    switch (m.type) {
      case 'hello':
        return this.openAi(m);
      case 'end':
        return this.endTurn();
      case 'cancel':
        if (this.music) return this.stopMusic('cancelled');
        return this.cancel(m.played_ms);
      case 'music':
        return this.sendMusic(String(m.id || ''));
      case 'tool_result': {
        const w = this.toolWaits.get(String(m.id));
        if (w) w(String(m.result ?? ''));
        return;
      }
      default:
        return this.sendRobot({ type: 'error', code: 'tipo_desconocido' });
    }
  }

  onRobotAudio(buf) {
    if (!this.ai) return; // sin hello no hay sesion
    const ms = (buf.length / 2 / ROBOT_RATE) * 1000;
    if (this.turnMs + ms > this.cfg.maxTurnAudioMs) return;
    this.turnMs += ms;
    const pcm24 = this.up.process(bytesToPcm(buf));
    const ev = JSON.stringify({ type: 'input_audio_buffer.append', audio: pcmToBytes(pcm24).toString('base64') });
    if (this.ready) this.ai.send(ev);
    else this.pending.push(ev);
  }

  endTurn() {
    if (!this.ai) return this.sendRobot({ type: 'error', code: 'sin_sesion' });
    if (this.turnMs < 100) {
      this.turnMs = 0;
      return this.sendRobot({ type: 'error', code: 'vacio' });
    }
    this.turnMs = 0;
    this.noise = false; // la transcripcion salio vacia: esta respuesta se descarta
    this.turnAnswered = false;
    this.heardSlot = this.remember('user', '', true); // la transcripcion llega despues
    this.up = new Resampler(ROBOT_RATE, AI_RATE); // cada frase empieza limpia
    this.said = '';
    this.sendAi({ type: 'input_audio_buffer.commit' });
    this.sendAi({ type: 'response.create' });
  }

  // played_ms: lo que alcanzo a sonar en el robot (el nino interrumpio).
  // El modelo "olvida" el resto de su respuesta, como en una charla real.
  cancel(playedMs) {
    if (this.responding) this.sendAi({ type: 'response.cancel' });
    if (Number.isFinite(playedMs) && this.audioItem) {
      const ms = Math.max(0, Math.min(Math.round(playedMs), Math.floor(this.audioItemMs)));
      this.sendAi({ type: 'conversation.item.truncate', item_id: this.audioItem, content_index: 0, audio_end_ms: ms });
      this.log(`interrumpido: sono ${ms} de ${Math.round(this.audioItemMs)} ms`);
      // Lo recordado tambien se corta (aprox. proporcional a lo que sono)
      if (this.lastSaid && this.audioItemMs > 0) {
        const t = this.lastSaid.text;
        this.lastSaid.text = t.slice(0, Math.round((t.length * ms) / this.audioItemMs)) + '...';
      }
      this.audioItem = null;
    }
    this.sendAi({ type: 'input_audio_buffer.clear' });
    this.turnMs = 0;
  }

  // ----------------------------------------------------------------- OpenAI
  sendAi(obj) {
    if (!this.ai) return;
    if (!this.ready) this.pending.push(JSON.stringify(obj)); // se envia al quedar lista la sesion
    else if (this.ai.readyState === WebSocket.OPEN) this.ai.send(JSON.stringify(obj));
  }

  openAi(hello) {
    if (this.ai) {
      if (this.ready) this.sendRobot({ type: 'ready' }); // hello repetido: la sesion ya existe
      return;
    }
    if (!this.cfg.apiKey) {
      this.sendRobot({ type: 'error', code: 'servidor' });
      return this.log('falta OPENAI_API_KEY');
    }
    const ai = this.connect(this.cfg, this.id);
    this.ai = ai;
    ai.on('open', () => {
      ai.send(
        JSON.stringify({
          type: 'session.update',
          session: {
            type: 'realtime',
            output_modalities: ['audio'],
            instructions: buildInstructions({ time: hello.time, alarms: hello.alarms, actividad: this.activities().contexto() }),
            audio: {
              input: {
                format: { type: 'audio/pcm', rate: AI_RATE },
                // El robot decide cuando empieza y termina la frase (su VAD propio).
                turn_detection: null,
                noise_reduction: { type: 'far_field' },
                transcription: { model: this.cfg.transcribeModel, language: 'es' },
              },
              output: { format: { type: 'audio/pcm', rate: AI_RATE }, voice: this.cfg.voice },
            },
            tools: TOOLS,
            tool_choice: 'auto',
            max_output_tokens: 1200,
            // confianza de la transcripcion: separa la voz de ruidos que salen con letras
            include: ['item.input_audio_transcription.logprobs'],
          },
        }),
      );
    });
    ai.on('message', (d) => this.onAi(d));
    ai.on('close', (code) => {
      if (!this.closed) {
        this.log(`OpenAI cerro la sesion (${code})`);
        this.sendRobot({ type: 'error', code: 'servidor' });
        this.close('OpenAI cerro');
      }
    });
    ai.on('error', (e) => this.log('error de conexion con OpenAI:', e.message));
  }

  onAi(data) {
    let ev;
    try {
      ev = JSON.parse(data.toString());
    } catch {
      return;
    }
    switch (ev.type) {
      case 'session.updated':
        if (!this.ready) {
          this.ready = true;
          this.restoreMemory();
          for (const p of this.pending) this.ai.send(p);
          this.pending = [];
          this.log(`sesion lista (${Date.now() - this.startedAt} ms)`);
          this.sendRobot({ type: 'ready' });
        }
        return;
      case 'response.created':
        this.responding = true;
        if (this.noise) this.silence(); // ya se sabia que no hubo voz
        return;
      case 'response.output_audio.delta': {
        if (ev.item_id !== this.audioItem) {
          this.audioItem = ev.item_id;
          this.audioItemMs = 0;
        }
        this.audioItemMs += (Buffer.byteLength(ev.delta, 'base64') / 2 / AI_RATE) * 1000;
        const pcm16 = this.down.process(bytesToPcm(Buffer.from(ev.delta, 'base64')));
        if (pcm16.length && this.robot.readyState === WebSocket.OPEN) this.robot.send(pcmToBytes(pcm16), { binary: true });
        return;
      }
      case 'response.output_audio_transcript.delta':
        this.said += ev.delta || '';
        return;
      case 'response.output_audio_transcript.done':
        if (typeof ev.transcript === 'string') this.said = ev.transcript;
        return this.onSaid(this.said);
      case 'conversation.item.input_audio_transcription.completed':
        return this.onHeard(ev.transcript || '', ev.item_id, ev.logprobs);
      case 'response.done':
        this.responding = false;
        return this.onResponseDone(ev.response || {});
      case 'error': {
        const e = ev.error || {};
        if (BENIGN.has(e.code)) return;
        this.log(`error de OpenAI: ${e.code || e.type}: ${e.message || ''}`);
        const limit = /rate_limit|quota/.test(`${e.code} ${e.type}`);
        return this.sendRobot({ type: 'error', code: limit ? 'limite' : 'servidor' });
      }
      default:
        return;
    }
  }

  // --- Memoria de la conversacion -------------------------------------------
  // La sesion de OpenAI ya recuerda todo mientras siga abierta. Esto solo sirve
  // si se reabre (WiFi del robot, reinicio, limite de 60 min): se le pasa lo
  // hablado como texto para que la charla siga. Solo en RAM, se olvida en memoryMs.
  remember(role, text, keepEmpty = false) {
    const t = String(text || '').trim().slice(0, 500);
    if (!t && !keepEmpty) return null;
    const m = this.memory;
    if (Date.now() - m.at > this.cfg.memoryMs) m.items = [];
    const item = { role, text: t };
    m.items.push(item);
    if (m.items.length > this.cfg.memoryTurns) m.items.splice(0, m.items.length - this.cfg.memoryTurns);
    m.at = Date.now();
    return item;
  }

  restoreMemory() {
    const m = this.memory;
    if (!m.items.length) return;
    if (Date.now() - m.at > this.cfg.memoryMs) {
      m.items = [];
      return;
    }
    const items = m.items.filter((i) => i.text);
    for (const i of items) {
      const type = i.role === 'user' ? 'input_text' : 'output_text';
      this.ai.send(JSON.stringify({ type: 'conversation.item.create', item: { type: 'message', role: i.role, content: [{ type, text: i.text }] } }));
    }
    this.log(`conversacion retomada (${items.length} mensajes)`);
  }

  onHeard(text, itemId, logprobs) {
    // La respuesta se pide sin esperar a la transcripcion (es mas rapido). Si al
    // final no habia palabras (ruido, un golpe, su propio eco) o el transcriptor
    // apenas esta seguro (ruido que sale como "Halt." o "Esto."), no se contesta.
    const conf = confianza(logprobs);
    const confTxt = conf == null ? '' : ` (confianza ${conf.toFixed(2)})`;
    if (this.heardSlot && !/\p{L}/u.test(String(text || ''))) return this.discardTurn(itemId, 'no se oyo ninguna palabra');
    if (this.heardSlot && conf != null && conf < this.cfg.minConfidence)
      return this.discardTurn(itemId, `parecia ruido${confTxt}${this.cfg.logTranscripts ? `: "${text}"` : ''}`);
    // La transcripcion llega a su ritmo: va en el hueco reservado al cerrar el turno
    if (this.heardSlot && !this.heardSlot.text) this.heardSlot.text = String(text || '').trim().slice(0, 500);
    else this.remember('user', text);
    this.heardSlot = null;
    if (this.cfg.logTranscripts) this.log(`oyo: "${text}"${confTxt}`);
    this.sendRobot({ type: 'heard', text });
    if (this.cfg.moderation && text) {
      moderate(this.cfg, text).then((r) => {
        if (r.flagged) this.log(`aviso de moderacion en lo que dijo el nino: ${r.categories.join(', ')}`);
      });
    }
  }

  // Sin voz en el turno: se corta la respuesta y se olvida, en la sesion y en la memoria.
  discardTurn(itemId, motivo) {
    this.forget(this.heardSlot);
    this.heardSlot = null;
    this.log(`${motivo}: no respondo`);
    if (itemId) this.sendAi({ type: 'conversation.item.delete', item_id: itemId });
    if (this.turnAnswered) {
      // llego tarde: la respuesta ya sono entera; al menos no se recuerda
      this.forget(this.lastSaid);
      for (const id of this.lastOutputIds || []) this.sendAi({ type: 'conversation.item.delete', item_id: id });
      return;
    }
    this.noise = true;
    this.sendRobot({ type: 'heard', text: '' });
    if (this.responding) this.silence();
  }

  silence() {
    this.sendRobot({ type: 'stop' });
    this.sendAi({ type: 'response.cancel' });
  }

  forget(item) {
    const i = item ? this.memory.items.indexOf(item) : -1;
    if (i >= 0) this.memory.items.splice(i, 1);
  }

  onSaid(text) {
    if (this.noise) return;
    const mem = this.remember('assistant', text);
    this.lastSaid = mem;
    if (this.cfg.logTranscripts) this.log(`dijo: "${text}"`);
    this.sendRobot({ type: 'said', text });
    if (this.cfg.moderation && text) {
      moderate(this.cfg, text).then((r) => {
        if (!r.flagged) return;
        // Segunda red de seguridad: el audio ya esta en camino; se corta en el robot.
        this.log(`respuesta de Jivo bloqueada por moderacion: ${r.categories.join(', ')}`);
        if (mem) mem.text = ''; // no se recuerda
        this.sendRobot({ type: 'stop' });
        this.cancel();
      });
    }
  }

  async onResponseDone(resp) {
    this.lastOutputIds = (resp.output || []).map((o) => o.id).filter(Boolean);
    if (this.noise) for (const id of this.lastOutputIds) this.sendAi({ type: 'conversation.item.delete', item_id: id });
    const calls = this.noise ? [] : (resp.output || []).filter((o) => o.type === 'function_call');
    if (resp.status !== 'completed' || calls.length === 0) {
      this.turnAnswered = true;
      this.down = new Resampler(AI_RATE, ROBOT_RATE);
      return this.sendRobot({ type: 'done', status: resp.status || 'completed' });
    }
    for (const c of calls) {
      let args = {};
      try {
        args = JSON.parse(c.arguments || '{}');
      } catch {
        /* argumentos no validos: se envia vacio */
      }
      let result;
      // Las de actividades las resuelve el servidor; las demas, el robot.
      // Siempre se pide despues la respuesta hablada: Jivo habla CON el resultado
      // (si no, a veces anotaba el punto y se olvidaba de la siguiente pregunta).
      if (SERVER_TOOLS.has(c.name)) result = this.runOnServer(c.name, args);
      else result = await this.runOnRobot(c.call_id, c.name, args);
      this.log(`funcion ${c.name} -> ${result}`);
      this.sendAi({ type: 'conversation.item.create', item: { type: 'function_call_output', call_id: c.call_id, output: result } });
    }
    this.said = '';
    this.sendAi({ type: 'response.create' });
  }

  // --- Actividades (puntos, rondas, dificultad) -------------------------------
  activities() {
    const m = this.memory;
    if (Date.now() - m.at > this.cfg.memoryMs && m.at) m.actividades = new Actividades(); // memoria caducada: de cero
    return m.actividades;
  }

  runOnServer(name, args) {
    const act = this.activities();
    this.memory.at = Date.now();
    if (name === 'empezar_actividad') return act.empezar(String(args.id || ''), Number(args.nivel)).texto;
    if (name === 'anotar_respuesta') return act.anotar(args).texto;
    return act.terminar(String(args.motivo || '')).texto;
  }

  // --- Audios de la biblioteca (musica, animales, efectos) -------------------
  // Se envian a 2x tiempo real tras un colchon de 4 s: el robot tiene 20 s de buffer.
  sendMusic(id) {
    this.stopMusic();
    const info = infoAudio(id);
    const pcm = info && pcmAudio(id);
    if (!pcm) {
      this.sendRobot({ type: 'music_start', id, face: 'CONFUSED', ms: 0 });
      return this.sendRobot({ type: 'music_end', status: 'unknown' });
    }
    const ms = Math.round((pcm.length / 2 / ROBOT_RATE) * 1000);
    this.log(`audio ${id} (${(ms / 1000).toFixed(1)} s)`);
    this.sendRobot({ type: 'music_start', id, face: info.cara, ms });
    const step = MUSIC_CHUNK * 2; // bytes
    let off = 0;
    const send = (bytes) => {
      const end = Math.min(pcm.length, off + bytes);
      if (this.robot.readyState === WebSocket.OPEN && end > off) this.robot.send(pcm.subarray(off, end), { binary: true });
      off = end;
    };
    for (let k = 0; k < MUSIC_AHEAD_MS / 1000; k++) send(step); // tramas de 1 s: caben en el buffer de mensajes del robot
    this.music = { timer: null };
    const tick = () => {
      if (!this.music) return;
      if (off >= pcm.length) return this.stopMusic('completed');
      this.touch();
      send(step);
      this.music.timer = setTimeout(tick, (MUSIC_CHUNK / ROBOT_RATE) * 500);
    };
    tick();
  }

  stopMusic(status) {
    if (!this.music) return;
    clearTimeout(this.music.timer);
    this.music = null;
    if (status) this.sendRobot({ type: 'music_end', status });
  }

  runOnRobot(id, name, args) {
    return new Promise((resolve) => {
      const t = setTimeout(() => {
        this.toolWaits.delete(id);
        resolve('El robot no respondio.');
      }, this.cfg.toolTimeoutMs);
      this.toolWaits.set(id, (r) => {
        clearTimeout(t);
        this.toolWaits.delete(id);
        resolve(r);
      });
      this.sendRobot({ type: 'tool', id, name, args });
    });
  }

  // ---------------------------------------------------------------- cierre
  checkTimeouts() {
    const now = Date.now();
    if (now - this.lastUse > this.cfg.sessionIdleMs) this.close('inactiva');
    else if (now - this.startedAt > this.cfg.sessionMaxMs) this.close('duracion maxima');
  }

  close(why) {
    if (this.closed) return;
    this.closed = true;
    clearInterval(this.timer);
    this.stopMusic();
    for (const w of this.toolWaits.values()) w('Conversacion cerrada.');
    this.log(`conversacion cerrada: ${why}`);
    try {
      this.ai?.close();
    } catch {}
    try {
      this.robot.close(1000, why.slice(0, 100));
    } catch {}
  }
}
