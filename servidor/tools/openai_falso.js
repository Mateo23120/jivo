// OpenAI FALSO, solo para pruebas del sistema sin gastar saldo.
//
// Imita lo minimo de la Realtime API para probar el camino completo
// robot -> servidor -> "IA" -> servidor -> robot: recibe la voz y responde con
// un TONO de 1 s (no es una conversacion: no entiende nada) y el texto
// "[prueba] recibi X s de voz". Asi se miden latencias, reproduccion,
// interrupciones y reconexiones con el hardware real.
//
// Uso (dos terminales, en servidor/):
//   node tools/openai_falso.js            (escucha en ws://127.0.0.1:9999)
//   $env:OPENAI_REALTIME_URL="ws://127.0.0.1:9999"; npm start
import { WebSocketServer } from 'ws';

const PORT = Number(process.env.PORT_FALSO || 9999);
const RATE = 24000;
const wss = new WebSocketServer({ port: PORT, host: '127.0.0.1' });
console.log(`[falso] OpenAI de PRUEBA en ws://127.0.0.1:${PORT} (responde con un tono)`);

function tone(ms, hz = 660) {
  const n = Math.round((RATE * ms) / 1000);
  const b = Buffer.alloc(n * 2);
  for (let i = 0; i < n; i++) {
    const env = Math.min(1, i / 480, (n - i) / 480);
    b.writeInt16LE(Math.round(8000 * env * Math.sin((2 * Math.PI * hz * i) / RATE)), i * 2);
  }
  return b;
}

wss.on('connection', (ws) => {
  let bytes = 0;
  let item = 0;
  const send = (o) => ws.send(JSON.stringify(o));
  ws.on('message', (d) => {
    const ev = JSON.parse(d.toString());
    switch (ev.type) {
      case 'session.update':
        return send({ type: 'session.updated', session: {} });
      case 'input_audio_buffer.append':
        bytes += Buffer.from(ev.audio, 'base64').length;
        return;
      case 'input_audio_buffer.clear':
        bytes = 0;
        return;
      case 'conversation.item.create':
        if (ev.item?.type === 'message') console.log(`[falso] memoria recibida: ${ev.item.role}: ${ev.item.content?.[0]?.text}`);
        return;
      case 'conversation.item.truncate':
        console.log(`[falso] recorte de ${ev.item_id} a ${ev.audio_end_ms} ms`);
        return;
      case 'response.create': {
        const secs = (bytes / 2 / RATE).toFixed(1);
        bytes = 0;
        const id = `item_${++item}`;
        send({ type: 'response.created', response: {} });
        send({ type: 'conversation.item.input_audio_transcription.completed', transcript: `[prueba] (${secs} s de voz)` });
        const audio = tone(1000);
        for (let i = 0; i < audio.length; i += 4800) {
          send({ type: 'response.output_audio.delta', item_id: id, delta: audio.subarray(i, i + 4800).toString('base64') });
        }
        send({ type: 'response.output_audio_transcript.done', transcript: `[prueba] recibi ${secs} s de voz` });
        send({ type: 'response.done', response: { status: 'completed', output: [] } });
        console.log(`[falso] respuesta de prueba a ${secs} s de voz`);
        return;
      }
      default:
        return;
    }
  });
});
