// Comprueba que el servidor acepta el WebSocket escrito a mano del firmware
// (ROBOT_ASISTENTE/src/ai.cpp): mismo saludo HTTP y tramas enmascaradas.
import test from 'node:test';
import assert from 'node:assert/strict';
import net from 'node:net';
import crypto from 'node:crypto';
import { WebSocketServer } from 'ws';
import { createJivoServer } from '../src/server.js';
import { loadConfig } from '../src/config.js';

const TOKEN = 'token-de-prueba-123456';

// Igual que Ws::sendFrame del firmware
function frame(op, payload) {
  const n = payload.length;
  const h = [0x80 | op];
  if (n < 126) h.push(0x80 | n);
  else if (n < 65536) h.push(0x80 | 126, n >> 8, n & 0xff);
  else h.push(0x80 | 127, 0, 0, 0, 0, (n >>> 24) & 0xff, (n >> 16) & 0xff, (n >> 8) & 0xff, n & 0xff);
  const mask = crypto.randomBytes(4);
  const body = Buffer.from(payload).map((b, i) => b ^ mask[i & 3]);
  return Buffer.concat([Buffer.from(h), mask, body]);
}

// Lee tramas sin enmascarar del servidor
function frameReader(onFrame) {
  let buf = Buffer.alloc(0);
  return (chunk) => {
    buf = Buffer.concat([buf, chunk]);
    for (;;) {
      if (buf.length < 2) return;
      let n = buf[1] & 0x7f;
      let off = 2;
      if (n === 126) { if (buf.length < 4) return; n = buf.readUInt16BE(2); off = 4; }
      else if (n === 127) { if (buf.length < 10) return; n = Number(buf.readBigUInt64BE(2)); off = 10; }
      if (buf.length < off + n) return;
      onFrame(buf[0] & 0x0f, buf.subarray(off, off + n));
      buf = buf.subarray(off + n);
    }
  };
}

test('el saludo y las tramas del firmware funcionan con el servidor', async () => {
  const fake = new WebSocketServer({ port: 0, host: '127.0.0.1' });
  await new Promise((r) => fake.on('listening', r));
  const got = [];
  fake.on('connection', (ws) =>
    ws.on('message', (d) => {
      const ev = JSON.parse(d.toString());
      got.push(ev.type);
      if (ev.type === 'session.update') ws.send(JSON.stringify({ type: 'session.updated' }));
    }),
  );
  const cfg = loadConfig({
    apiKey: 'sk-falsa',
    realtimeUrl: `ws://127.0.0.1:${fake.address().port}`,
    moderation: false,
    devices: [{ id: 'jivo1', token: TOKEN }],
  });
  const { server } = createJivoServer(cfg, { log: () => {} });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));

  const sock = net.connect(server.address().port, '127.0.0.1');
  await new Promise((r) => sock.on('connect', r));
  const key = crypto.randomBytes(16).toString('base64');
  // Mismo texto que Ws::open() del firmware
  sock.write(
    `GET /robot HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ${key}\r\nAuthorization: Bearer ${TOKEN}\r\n\r\n`,
  );

  const frames = [];
  let headerDone = false;
  let pending = Buffer.alloc(0);
  const reader = frameReader((op, data) => frames.push({ op, text: op === 1 ? data.toString() : null }));
  const status = await new Promise((resolve) => {
    sock.on('data', (chunk) => {
      if (headerDone) return reader(chunk);
      pending = Buffer.concat([pending, chunk]);
      const end = pending.indexOf('\r\n\r\n');
      if (end < 0) return;
      headerDone = true;
      resolve(pending.subarray(0, pending.indexOf('\r\n')).toString());
      if (pending.length > end + 4) reader(pending.subarray(end + 4));
    });
  });
  assert.match(status, / 101 /);

  sock.write(frame(1, Buffer.from(JSON.stringify({ type: 'hello', time: 'x', alarms: 'ninguna' }))));
  await new Promise((r) => setTimeout(r, 200));
  assert.ok(frames.some((f) => f.text && JSON.parse(f.text).type === 'ready'), 'recibe ready');

  sock.write(frame(2, Buffer.alloc(3200))); // 100 ms de voz, como CHUNK del firmware
  sock.write(frame(2, Buffer.alloc(3200)));
  sock.write(frame(1, Buffer.from('{"type":"end"}')));
  await new Promise((r) => setTimeout(r, 200));
  assert.ok(got.includes('input_audio_buffer.append'));
  assert.deepEqual(got.slice(-2), ['input_audio_buffer.commit', 'response.create']);

  sock.destroy();
  server.close();
  fake.close();
});
