// Hace de robot desde el PC: envia un WAV (16 kHz, 16 bit, mono) al servidor
// y guarda la voz de Jivo en respuesta.wav.
//
//   node tools/probar_desde_pc.js <archivo.wav> [ws://localhost:8080/robot] [token]
//
// El token por defecto es el del primer robot de DEVICE_TOKENS en .env.
import fs from 'node:fs';
import WebSocket from 'ws';

const [file, url = 'ws://localhost:8080/robot', tokenArg] = process.argv.slice(2);
if (!file) {
  console.log('Uso: node tools/probar_desde_pc.js <archivo.wav> [url] [token]');
  process.exit(1);
}
const token = tokenArg || (process.env.DEVICE_TOKENS || '').split(',')[0].split(':').slice(1).join(':');

function readWav16kMono(path) {
  const b = fs.readFileSync(path);
  if (b.toString('ascii', 0, 4) !== 'RIFF') throw new Error('no es un WAV');
  let off = 12;
  let fmt;
  while (off + 8 <= b.length) {
    const id = b.toString('ascii', off, off + 4);
    const size = b.readUInt32LE(off + 4);
    if (id === 'fmt ') fmt = { ch: b.readUInt16LE(off + 10), rate: b.readUInt32LE(off + 12), bits: b.readUInt16LE(off + 22) };
    if (id === 'data') {
      if (!fmt || fmt.ch !== 1 || fmt.rate !== 16000 || fmt.bits !== 16)
        throw new Error(`el WAV debe ser 16 kHz / 16 bit / mono (es ${fmt?.rate} Hz, ${fmt?.bits} bit, ${fmt?.ch} canales)`);
      return b.subarray(off + 8, off + 8 + size);
    }
    off += 8 + size + (size & 1);
  }
  throw new Error('WAV sin datos');
}

function writeWav(path, pcm, rate = 16000) {
  const h = Buffer.alloc(44);
  h.write('RIFF', 0);
  h.writeUInt32LE(36 + pcm.length, 4);
  h.write('WAVEfmt ', 8);
  h.writeUInt32LE(16, 16);
  h.writeUInt16LE(1, 20);
  h.writeUInt16LE(1, 22);
  h.writeUInt32LE(rate, 24);
  h.writeUInt32LE(rate * 2, 28);
  h.writeUInt16LE(2, 32);
  h.writeUInt16LE(16, 34);
  h.write('data', 36);
  h.writeUInt32LE(pcm.length, 40);
  fs.writeFileSync(path, Buffer.concat([h, pcm]));
}

const voice = readWav16kMono(file);
const t0 = Date.now();
const ms = () => `${Date.now() - t0} ms`;
const reply = [];
let firstAudio = 0;

const ws = new WebSocket(url, { headers: { Authorization: `Bearer ${token}` } });
ws.on('unexpected-response', (_, res) => {
  console.log(`Rechazado: HTTP ${res.statusCode} (revisa el token)`);
  process.exit(1);
});
ws.on('error', (e) => {
  console.log('No se pudo conectar:', e.message);
  process.exit(1);
});
ws.on('open', () => {
  console.log(`[${ms()}] conectado, abriendo sesion...`);
  ws.send(JSON.stringify({ type: 'hello', time: new Date().toLocaleString('es'), alarms: 'ninguna' }));
});
ws.on('message', async (d, bin) => {
  if (bin) {
    if (!firstAudio) {
      firstAudio = Date.now();
      console.log(`[${ms()}] primera voz de Jivo`);
    }
    reply.push(Buffer.from(d));
    return;
  }
  const m = JSON.parse(d.toString());
  if (m.type === 'ready') {
    console.log(`[${ms()}] sesion lista, enviando ${(voice.length / 32000).toFixed(1)} s de voz`);
    for (let i = 0; i < voice.length; i += 3200) ws.send(voice.subarray(i, i + 3200), { binary: true }); // 100 ms
    ws.send(JSON.stringify({ type: 'end' }));
  } else if (m.type === 'heard') console.log(`[${ms()}] Jivo oyo: "${m.text}"`);
  else if (m.type === 'said') console.log(`[${ms()}] Jivo dijo: "${m.text}"`);
  else if (m.type === 'tool') {
    console.log(`[${ms()}] funcion pedida al robot: ${m.name} ${JSON.stringify(m.args)}`);
    ws.send(JSON.stringify({ type: 'tool_result', id: m.id, result: 'Hecho.' }));
  } else if (m.type === 'error') {
    console.log(`[${ms()}] ERROR: ${m.code} (mira el registro del servidor)`);
    ws.close();
    process.exitCode = 1;
  }
  else if (m.type === 'stop') console.log(`[${ms()}] el servidor corto la respuesta (moderacion o sin palabras)`);
  else if (m.type === 'done') {
    const pcm = Buffer.concat(reply);
    writeWav('respuesta.wav', pcm);
    console.log(`[${ms()}] fin (${m.status}). ${(pcm.length / 32000).toFixed(1)} s de voz guardados en respuesta.wav`);
    ws.close();
  }
});
