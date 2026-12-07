// Actividades: catalogo, motor de puntos/dificultad, audios y su paso por el relay.
import test from 'node:test';
import assert from 'node:assert/strict';
import WebSocket, { WebSocketServer } from 'ws';
import { ACTIVIDADES, CATEGORIAS, resumenCatalogo } from '../src/actividades/catalogo.js';
import { Actividades } from '../src/actividades/motor.js';
import { biblioteca, leerWav, pcmAudio } from '../src/musica/audios.js';
import { TOOLS } from '../src/prompt.js';
import { createJivoServer } from '../src/server.js';
import { loadConfig } from '../src/config.js';

test('catalogo: ids unicos, categorias validas y audios que existen', () => {
  const ids = new Set();
  const cats = new Set(biblioteca().map((a) => a.categoria));
  for (const a of ACTIVIDADES) {
    assert.ok(!ids.has(a.id), `id repetido: ${a.id}`);
    ids.add(a.id);
    assert.ok(CATEGORIAS[a.categoria], `categoria: ${a.categoria}`);
    assert.ok(a.reglas && a.pedidos?.length, a.id);
    for (const c of a.audios || []) assert.ok(cats.has(c), `${a.id} usa audios "${c}" que no existen`);
  }
  for (const cat of Object.keys(CATEGORIAS)) assert.ok(ACTIVIDADES.some((a) => a.categoria === cat), cat);
  assert.match(resumenCatalogo(), /adivinanzas/);
  const enumAudios = TOOLS.find((t) => t.name === 'reproducir_audio').parameters.properties.id.enum;
  assert.deepEqual(enumAudios, biblioteca().map((a) => a.id));
});

test('motor: puntos, rondas, sube y baja de nivel, fin y cambio de actividad', () => {
  const m = new Actividades();
  assert.match(m.anotar({ correcta: true }).texto, /No hay ninguna actividad/);
  assert.match(m.empezar('no_existe').texto, /No existe/);
  assert.match(m.empezar('reto_matematicas').texto, /Nivel de dificultad 1 .*Dura unas 5 preguntas/);
  m.anotar({ correcta: true, pregunta: '2+2', respuesta: '4' });
  m.anotar({ correcta: true });
  assert.match(m.anotar({ correcta: true }).texto, /Sube la dificultad: ahora nivel 2/);
  m.anotar({ correcta: false });
  const r = m.anotar({ correcta: false });
  assert.match(r.texto, /baja la dificultad a nivel 1/);
  assert.match(r.texto, /Puntos: 3 de 5\. Ronda 5 de 5/);
  assert.match(r.texto, /última ronda.*celebrar.*terminar_actividad/);
  assert.match(m.contexto(), /Reto de matemáticas.*3 de 5 aciertos/);
  // cambiar de actividad cierra la anterior y la resume
  const otra = m.empezar('cuento_animales');
  assert.match(otra.texto, /Terminada: Reto de matemáticas \(3 de 5 aciertos/);
  assert.match(otra.texto, /Audios que puedes usar.*vaca/);
  assert.match(m.terminar('se acabo').texto, /Terminada: Cuento de animales \(sin puntos/);
  assert.match(m.contexto(), /recientes.*cuento_animales, reto_matematicas/);
  // el nivel alcanzado se recuerda para la proxima vez
  m.empezar('memoria', 4);
  assert.match(m.terminar().texto, /nivel 4|sin puntos/);
  assert.match(m.empezar('memoria').texto, /Nivel de dificultad 4/);
});

test('audios: todos se generan a 16 kHz y los WAV de cualquier formato se convierten', () => {
  for (const a of biblioteca()) {
    const b = pcmAudio(a.id);
    assert.ok(b.length > 16000 && b.length <= 90 * 32000, a.id);
  }
  // WAV estereo de 44.1 kHz, 1 s -> 16000 muestras mono
  const n = 44100;
  const h = Buffer.alloc(44 + n * 4);
  h.write('RIFF', 0); h.writeUInt32LE(36 + n * 4, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(16, 16);
  h.writeUInt16LE(1, 20); h.writeUInt16LE(2, 22); h.writeUInt32LE(44100, 24); h.writeUInt32LE(44100 * 4, 28);
  h.writeUInt16LE(4, 32); h.writeUInt16LE(16, 34); h.write('data', 36); h.writeUInt32LE(n * 4, 40);
  for (let i = 0; i < n; i++) {
    const v = Math.round(10000 * Math.sin((2 * Math.PI * 440 * i) / 44100));
    h.writeInt16LE(v, 44 + i * 4); h.writeInt16LE(v, 46 + i * 4);
  }
  const pcm = leerWav(h);
  assert.ok(Math.abs(pcm.length - 16000) < 40, `${pcm.length}`);
  assert.ok(Math.max(...pcm.slice(1000, 2000)) > 9000);
});

async function setup() {
  const fake = new WebSocketServer({ port: 0, host: '127.0.0.1' });
  await new Promise((r) => fake.on('listening', r));
  const got = [];
  let aiSock;
  fake.on('connection', (ws) => {
    aiSock = ws;
    ws.on('message', (d) => {
      const ev = JSON.parse(d.toString());
      got.push(ev);
      if (ev.type === 'session.update') ws.send(JSON.stringify({ type: 'session.updated', session: {} }));
    });
  });
  const cfg = loadConfig({ apiKey: 'sk-falsa', realtimeUrl: `ws://127.0.0.1:${fake.address().port}`, moderation: false, devices: [{ id: 'jivo1', token: 'tok-123456789012' }] });
  const { server } = createJivoServer(cfg, { log: () => {} });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  const robot = new WebSocket(`ws://127.0.0.1:${server.address().port}/robot`, { headers: { Authorization: 'Bearer tok-123456789012' } });
  await new Promise((r) => robot.on('open', r));
  const msgs = [];
  robot.on('message', (d, bin) => msgs.push(bin ? { binary: d.length } : JSON.parse(d.toString())));
  robot.send(JSON.stringify({ type: 'hello', time: 'lunes', alarms: 'ninguna' }));
  await new Promise((r) => setTimeout(r, 100));
  const fin = () => { robot.close(); server.close(); fake.close(); };
  return { got, ai: () => aiSock, robot, msgs, fin };
}
const espera = (ms) => new Promise((r) => setTimeout(r, ms));

test('relay: las funciones de actividades las resuelve el servidor, no el robot', async () => {
  const s = await setup();
  const ai = s.ai();
  // 1) empezar_actividad sin haber hablado: el servidor responde y pide la respuesta hablada
  ai.send(JSON.stringify({ type: 'response.created', response: {} }));
  ai.send(JSON.stringify({ type: 'response.done', response: { status: 'completed', output: [{ type: 'function_call', name: 'empezar_actividad', call_id: 'c1', arguments: '{"id":"adivinanzas"}' }] } }));
  await espera(100);
  const out1 = s.got.find((e) => e.type === 'conversation.item.create' && e.item.call_id === 'c1');
  assert.match(out1.item.output, /Empieza: Adivinanzas/);
  assert.equal(s.got.at(-1).type, 'response.create');
  assert.ok(!s.msgs.some((m) => m.type === 'tool'), 'no se manda al robot');
  // 2) anotar_respuesta: tambien la resuelve el servidor y Jivo habla con el resultado
  s.got.length = 0;
  ai.send(JSON.stringify({ type: 'response.created', response: {} }));
  ai.send(JSON.stringify({ type: 'response.done', response: { status: 'completed', output: [{ type: 'function_call', name: 'anotar_respuesta', call_id: 'c2', arguments: '{"correcta":true}' }] } }));
  await espera(100);
  assert.match(s.got.find((e) => e.item?.call_id === 'c2').item.output, /Puntos: 1 de 1/);
  assert.equal(s.got.at(-1).type, 'response.create');
  assert.ok(!s.msgs.some((m) => m.type === 'tool' || m.type === 'done'));
  s.robot.close();
  await espera(100);
  s.fin();
});

test('relay: un audio de la biblioteca llega entero al robot, y se puede cortar', async () => {
  const s = await setup();
  s.robot.send(JSON.stringify({ type: 'music', id: 'acierto' }));
  await espera(300);
  const start = s.msgs.find((m) => m.type === 'music_start');
  assert.equal(start.face, 'HAPPY');
  const bytes = s.msgs.filter((m) => m.binary).reduce((n, m) => n + m.binary, 0);
  assert.equal(bytes, pcmAudio('acierto').length);
  assert.equal(s.msgs.at(-1).status, 'completed');
  // uno largo: se corta con cancel
  s.msgs.length = 0;
  s.robot.send(JSON.stringify({ type: 'music', id: 'baile_robot' }));
  await espera(100);
  s.robot.send(JSON.stringify({ type: 'cancel' }));
  await espera(100);
  const total = s.msgs.filter((m) => m.binary).reduce((n, m) => n + m.binary, 0);
  assert.ok(total < pcmAudio('baile_robot').length / 3, `envio ${total} bytes`);
  assert.equal(s.msgs.at(-1).status, 'cancelled');
  // desconocido: avisa sin colgarse
  s.msgs.length = 0;
  s.robot.send(JSON.stringify({ type: 'music', id: 'nada' }));
  await espera(100);
  assert.equal(s.msgs.at(-1).status, 'unknown');
  s.fin();
});
