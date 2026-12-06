// Servidor de JIVO. Escucha HTTP plano en PORT: en produccion va detras de
// HTTPS (Cloud Run, Fly.io, Caddy/Nginx), asi el robot conecta por wss://.
import crypto from 'node:crypto';
import http from 'node:http';
import { pathToFileURL } from 'node:url';
import { WebSocketServer } from 'ws';
import { loadConfig } from './config.js';
import { Relay } from './relay.js';

// Comparacion en tiempo constante (no revela cuantos caracteres coinciden)
function sameToken(a, b) {
  const ha = crypto.createHash('sha256').update(a).digest();
  const hb = crypto.createHash('sha256').update(b).digest();
  return crypto.timingSafeEqual(ha, hb);
}

export function authenticate(cfg, req) {
  const m = /^Bearer\s+(.+)$/i.exec(req.headers.authorization || '');
  if (!m) return null;
  const dev = cfg.devices.find((d) => sameToken(d.token, m[1].trim()));
  return dev ? dev.id : null;
}

export function createJivoServer(cfg = loadConfig(), relayOpts = {}) {
  const active = new Map(); // deviceId -> Relay (una conversacion por robot)
  const memories = new Map(); // deviceId -> lo hablado (texto, RAM), para seguir tras reconectar
  const wss = new WebSocketServer({ noServer: true, maxPayload: 256 * 1024 });

  const server = http.createServer((req, res) => {
    if (req.url === '/salud') {
      res.writeHead(200, { 'Content-Type': 'application/json' });
      return res.end(JSON.stringify({ ok: true, conversaciones: active.size }));
    }
    res.writeHead(404).end();
  });

  server.on('upgrade', (req, socket, head) => {
    socket.on('error', () => {}); // un cliente que corta de golpe no debe tumbar el servidor
    const id = req.url === '/robot' ? authenticate(cfg, req) : null;
    if (!id) {
      socket.end('HTTP/1.1 401 Unauthorized\r\nConnection: close\r\n\r\n');
      return;
    }
    wss.handleUpgrade(req, socket, head, (ws) => {
      active.get(id)?.close('nueva conexion del mismo robot');
      if (!memories.has(id)) memories.set(id, { items: [], at: 0 });
      const relay = new Relay(ws, id, cfg, { ...relayOpts, memory: memories.get(id) });
      active.set(id, relay);
      ws.on('close', () => {
        if (active.get(id) === relay) active.delete(id);
      });
    });
  });

  return { server, active };
}

if (import.meta.url === pathToFileURL(process.argv[1] || '').href) {
  const cfg = loadConfig();
  if (!cfg.apiKey) console.warn('[JIVO] AVISO: falta OPENAI_API_KEY en .env');
  if (!cfg.devices.length) console.warn('[JIVO] AVISO: DEVICE_TOKENS vacio (tokens de 16+ caracteres): ningun robot podra conectar');
  const { server } = createJivoServer(cfg);
  server.listen(cfg.port, () =>
    console.log(`[JIVO] servidor en el puerto ${cfg.port} | modelo ${cfg.model} | voz ${cfg.voice} | robots: ${cfg.devices.map((d) => d.id).join(', ') || '(ninguno)'}`),
  );
}
