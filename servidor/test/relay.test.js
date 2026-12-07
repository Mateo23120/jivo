// Prueba de extremo a extremo SIN OpenAI real: un servidor falso imita la
// Realtime API y un cliente hace de robot.
import test from 'node:test';
import assert from 'node:assert/strict';
import WebSocket, { WebSocketServer } from 'ws';
import { createJivoServer } from '../src/server.js';
import { loadConfig } from '../src/config.js';

const TOKEN = 'token-de-prueba-123456';

function listen(server) {
  return new Promise((r) => server.listen(0, '127.0.0.1', () => r(server.address().port)));
}
function nextMessage(ws, pred) {
  return new Promise((resolve) => {
    const h = (d, bin) => {
      const v = bin ? { binary: d } : JSON.parse(d.toString());
      if (pred(v)) {
        ws.off('message', h);
        resolve(v);
      }
    };
    ws.on('message', h);
  });
}

async function setup() {
  // --- OpenAI falso ---
  const fake = new WebSocketServer({ port: 0, host: '127.0.0.1' });
  await new Promise((r) => fake.on('listening', r));
  const got = []; // eventos recibidos por "OpenAI"
  let aiSock;
  let authHeader;
  fake.on('connection', (ws, req) => {
    aiSock = ws;
    authHeader = req.headers.authorization;
    ws.on('message', (d) => {
      const ev = JSON.parse(d.toString());
      got.push(ev);
      if (ev.type === 'session.update') ws.send(JSON.stringify({ type: 'session.updated', session: {} }));
    });
  });

  const cfg = loadConfig({
    apiKey: 'sk-falsa',
    realtimeUrl: `ws://127.0.0.1:${fake.address().port}`,
    moderation: false,
    devices: [{ id: 'jivo1', token: TOKEN }],
    toolTimeoutMs: 2000,
  });
  const { server } = createJivoServer(cfg, { log: () => {} });
  const port = await listen(server);
  return { fake, got, getAi: () => aiSock, getAuth: () => authHeader, server, port };
}

test('rechaza un robot sin token valido', async () => {
  const s = await setup();
  const ws = new WebSocket(`ws://127.0.0.1:${s.port}/robot`, { headers: { Authorization: 'Bearer malo' } });
  const status = await new Promise((r) => ws.on('unexpected-response', (_, res) => r(res.statusCode)).on('error', () => {}));
  assert.equal(status, 401);
  s.server.close();
  s.fake.close();
});

test('conversacion completa: voz, respuesta en audio, funcion en el robot', async () => {
  const s = await setup();
  const robot = new WebSocket(`ws://127.0.0.1:${s.port}/robot`, { headers: { Authorization: `Bearer ${TOKEN}` } });
  await new Promise((r) => robot.on('open', r));

  // 1. hello -> sesion configurada -> ready
  const ready = nextMessage(robot, (m) => m.type === 'ready');
  robot.send(JSON.stringify({ type: 'hello', time: 'lunes 10:00', alarms: 'ninguna' }));
  await ready;
  assert.equal(s.getAuth(), 'Bearer sk-falsa', 'la clave va solo del servidor a OpenAI');
  const upd = s.got.find((e) => e.type === 'session.update').session;
  assert.equal(upd.audio.input.format.rate, 24000);
  assert.equal(upd.audio.input.turn_detection, null);
  assert.match(upd.instructions, /lunes 10:00/);
  assert.ok(upd.tools.some((t) => t.name === 'cantar_cancion'));

  // 2. 0.5 s de voz a 16 kHz + fin de frase
  robot.send(Buffer.alloc(16000), { binary: true });
  robot.send(JSON.stringify({ type: 'end' }));
  await new Promise((r) => setTimeout(r, 150));
  const appended = s.got
    .filter((e) => e.type === 'input_audio_buffer.append')
    .reduce((n, e) => n + Buffer.from(e.audio, 'base64').length / 2, 0);
  assert.ok(Math.abs(appended - 12000) < 40, `muestras a 24 kHz: ${appended}`);
  const order = s.got.map((e) => e.type).filter((t) => t !== 'input_audio_buffer.append');
  assert.deepEqual(order.slice(-2), ['input_audio_buffer.commit', 'response.create']);

  // 3. OpenAI responde con audio y pide cantar
  const ai = s.getAi();
  const audio = nextMessage(robot, (m) => m.binary);
  const tool = nextMessage(robot, (m) => m.type === 'tool');
  ai.send(JSON.stringify({ type: 'response.created', response: {} }));
  ai.send(JSON.stringify({ type: 'response.output_audio.delta', item_id: 'it1', delta: Buffer.alloc(4800).toString('base64') }));
  ai.send(JSON.stringify({ type: 'response.output_audio_transcript.done', transcript: '¡Vamos a cantar!' }));
  ai.send(
    JSON.stringify({
      type: 'response.done',
      response: {
        status: 'completed',
        output: [{ type: 'function_call', name: 'cantar_cancion', call_id: 'c1', arguments: '{"cancion":"estrellita"}' }],
      },
    }),
  );
  const a = await audio;
  assert.ok(a.binary.length > 0 && a.binary.length % 2 === 0, 'audio PCM16 para el robot');
  const t = await tool;
  assert.deepEqual(t, { type: 'tool', id: 'c1', name: 'cantar_cancion', args: { cancion: 'estrellita' } });

  // 4. el robot ejecuta la funcion; el servidor devuelve el resultado y pide seguir
  robot.send(JSON.stringify({ type: 'tool_result', id: 'c1', result: 'Cancion lista.' }));
  await new Promise((r) => setTimeout(r, 100));
  const out = s.got.find((e) => e.type === 'conversation.item.create');
  assert.deepEqual(out.item, { type: 'function_call_output', call_id: 'c1', output: 'Cancion lista.' });
  assert.equal(s.got.at(-1).type, 'response.create');

  // 5. respuesta final -> done
  const done = nextMessage(robot, (m) => m.type === 'done');
  ai.send(JSON.stringify({ type: 'response.done', response: { status: 'completed', output: [] } }));
  assert.equal((await done).status, 'completed');

  // 6. interrupcion: cancel durante una respuesta
  ai.send(JSON.stringify({ type: 'response.created', response: {} }));
  await new Promise((r) => setTimeout(r, 50));
  robot.send(JSON.stringify({ type: 'cancel', played_ms: 5000 }));
  await new Promise((r) => setTimeout(r, 100));
  assert.ok(s.got.some((e) => e.type === 'response.cancel'));
  // recorta la ultima voz a lo que sono (como mucho lo que llego: 4800 bytes a 24 kHz = 100 ms)
  const tr = s.got.find((e) => e.type === 'conversation.item.truncate');
  assert.deepEqual(tr, { type: 'conversation.item.truncate', item_id: 'it1', content_index: 0, audio_end_ms: 100 });

  robot.close();
  s.server.close();
  s.fake.close();
});

test('si la sesion se reabre, la conversacion sigue (memoria en texto)', async () => {
  const s = await setup();
  const open = async () => {
    const r = new WebSocket(`ws://127.0.0.1:${s.port}/robot`, { headers: { Authorization: `Bearer ${TOKEN}` } });
    await new Promise((ok) => r.on('open', ok));
    const ready = nextMessage(r, (m) => m.type === 'ready');
    r.send(JSON.stringify({ type: 'hello', time: 'lunes 10:00', alarms: 'ninguna' }));
    await ready;
    return r;
  };

  // Sesion 1: el nino pregunta, Jivo responde (la transcripcion del nino llega DESPUES)
  let robot = await open();
  robot.send(Buffer.alloc(16000), { binary: true });
  robot.send(JSON.stringify({ type: 'end' }));
  await new Promise((r) => setTimeout(r, 50));
  const ai = s.getAi();
  ai.send(JSON.stringify({ type: 'response.output_audio_transcript.done', transcript: 'Los leones viven en la sabana.' }));
  ai.send(JSON.stringify({ type: 'conversation.item.input_audio_transcription.completed', transcript: '¿Donde viven los leones?' }));
  const done = nextMessage(robot, (m) => m.type === 'done');
  ai.send(JSON.stringify({ type: 'response.done', response: { status: 'completed', output: [] } }));
  await done;
  robot.close();
  await new Promise((r) => setTimeout(r, 100));

  // Sesion 2 (p. ej. el WiFi del robot se corto): recibe lo hablado, en orden
  s.got.length = 0;
  robot = await open();
  const items = s.got.filter((e) => e.type === 'conversation.item.create').map((e) => e.item);
  assert.deepEqual(items, [
    { type: 'message', role: 'user', content: [{ type: 'input_text', text: '¿Donde viven los leones?' }] },
    { type: 'message', role: 'assistant', content: [{ type: 'output_text', text: 'Los leones viven en la sabana.' }] },
  ]);
  robot.close();
  s.server.close();
  s.fake.close();
});

test('si no se oyo ninguna palabra, Jivo no responde ni lo recuerda', async () => {
  const s = await setup();
  const open = async () => {
    const r = new WebSocket(`ws://127.0.0.1:${s.port}/robot`, { headers: { Authorization: `Bearer ${TOKEN}` } });
    await new Promise((ok) => r.on('open', ok));
    const ready = nextMessage(r, (m) => m.type === 'ready');
    r.send(JSON.stringify({ type: 'hello', time: 'lunes 10:00', alarms: 'ninguna' }));
    await ready;
    return r;
  };
  let robot = await open();
  const ai = s.getAi();

  // Ruido: la respuesta ya empezo cuando llega la transcripcion vacia
  robot.send(Buffer.alloc(16000), { binary: true });
  robot.send(JSON.stringify({ type: 'end' }));
  await new Promise((r) => setTimeout(r, 50));
  ai.send(JSON.stringify({ type: 'response.created', response: {} }));
  const stop = nextMessage(robot, (m) => m.type === 'stop');
  ai.send(JSON.stringify({ type: 'conversation.item.input_audio_transcription.completed', item_id: 'u1', transcript: ' ... ' }));
  await stop;
  ai.send(JSON.stringify({ type: 'response.output_audio_transcript.done', transcript: '¡Hola! Aqui estoy.' }));
  const done = nextMessage(robot, (m) => m.type === 'done');
  ai.send(JSON.stringify({ type: 'response.done', response: { status: 'cancelled', output: [{ id: 'a1', type: 'message' }] } }));
  await done;
  await new Promise((r) => setTimeout(r, 50));
  assert.ok(s.got.some((e) => e.type === 'response.cancel'));
  const deleted = s.got.filter((e) => e.type === 'conversation.item.delete').map((e) => e.item_id);
  assert.deepEqual(deleted, ['u1', 'a1'], 'se borra de la sesion lo oido y lo respondido');

  // Ruido antes de que empiece la respuesta: se corta en cuanto empieza
  s.got.length = 0;
  robot.send(Buffer.alloc(16000), { binary: true });
  robot.send(JSON.stringify({ type: 'end' }));
  await new Promise((r) => setTimeout(r, 50));
  ai.send(JSON.stringify({ type: 'conversation.item.input_audio_transcription.completed', item_id: 'u2', transcript: '' }));
  const stop2 = nextMessage(robot, (m) => m.type === 'stop');
  ai.send(JSON.stringify({ type: 'response.created', response: {} }));
  await stop2;
  ai.send(JSON.stringify({ type: 'response.done', response: { status: 'cancelled', output: [] } }));
  robot.close();
  await new Promise((r) => setTimeout(r, 100));

  // Al reabrir la sesion no hay nada que recordar de esos turnos
  s.got.length = 0;
  robot = await open();
  assert.equal(s.got.filter((e) => e.type === 'conversation.item.create').length, 0);
  robot.close();
  s.server.close();
  s.fake.close();
});

test('ruido que sale con letras pero con poca confianza: no se responde; voz clara si', async () => {
  const s = await setup();
  const robot = new WebSocket(`ws://127.0.0.1:${s.port}/robot`, { headers: { Authorization: `Bearer ${TOKEN}` } });
  await new Promise((ok) => robot.on('open', ok));
  const ready = nextMessage(robot, (m) => m.type === 'ready');
  robot.send(JSON.stringify({ type: 'hello', time: 'lunes 10:00', alarms: 'ninguna' }));
  await ready;
  const ai = s.getAi();
  assert.ok(
    s.got.some((e) => e.type === 'session.update' && (e.session.include || []).includes('item.input_audio_transcription.logprobs')),
    'se piden las probabilidades de la transcripcion',
  );

  // "Halt." con baja confianza (media 0.20): se corta y se borra
  robot.send(Buffer.alloc(16000), { binary: true });
  robot.send(JSON.stringify({ type: 'end' }));
  await new Promise((r) => setTimeout(r, 50));
  ai.send(JSON.stringify({ type: 'response.created', response: {} }));
  const stop = nextMessage(robot, (m) => m.type === 'stop');
  const lpBajo = [{ token: 'Hal', logprob: Math.log(0.15), bytes: [] }, { token: 't.', logprob: Math.log(0.27), bytes: [] }];
  ai.send(JSON.stringify({ type: 'conversation.item.input_audio_transcription.completed', item_id: 'u1', transcript: 'Halt.', logprobs: lpBajo }));
  await stop;
  ai.send(JSON.stringify({ type: 'response.done', response: { status: 'cancelled', output: [] } }));
  await new Promise((r) => setTimeout(r, 50));
  assert.ok(s.got.some((e) => e.type === 'conversation.item.delete' && e.item_id === 'u1'));

  // "cinco" con alta confianza: se responde normal
  s.got.length = 0;
  robot.send(Buffer.alloc(16000), { binary: true });
  robot.send(JSON.stringify({ type: 'end' }));
  await new Promise((r) => setTimeout(r, 50));
  const heard = nextMessage(robot, (m) => m.type === 'heard' && m.text === 'cinco');
  ai.send(JSON.stringify({ type: 'conversation.item.input_audio_transcription.completed', item_id: 'u2', transcript: 'cinco', logprobs: [{ token: 'cinco', logprob: -0.03, bytes: [] }] }));
  await heard;
  await new Promise((r) => setTimeout(r, 50));
  assert.ok(!s.got.some((e) => e.type === 'conversation.item.delete'), 'la voz clara no se borra');
  assert.ok(!s.got.some((e) => e.type === 'response.cancel'), 'ni se corta');
  robot.close();
  s.server.close();
  s.fake.close();
});
