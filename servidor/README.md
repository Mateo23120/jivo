# Servidor de JIVO

Intermediario entre el robot (ESP32-S3) y **OpenAI Realtime** (`gpt-realtime-2.1-mini`).
La clave de OpenAI vive **solo aquí**. El robot se identifica con un token propio, que se puede revocar.

```
robot ──WebSocket (PCM 16 kHz + JSON)──▶ servidor ──WebSocket (PCM 24 kHz)──▶ OpenAI
```

El servidor:
- guarda la clave, la personalidad y las reglas de seguridad infantil (`src/prompt.js`);
- convierte el audio de 16 a 24 kHz y de vuelta (`src/resampler.js`);
- reenvía al robot las funciones (alarmas, cantar, volumen…) y devuelve el resultado a la IA;
- revisa lo que dice Jivo con la API de moderación y corta la respuesta si no es apropiada;
- no guarda conversaciones. Con `LOG_TRANSCRIPTS=1` las imprime, solo para depurar.

## Puesta en marcha (PC, Node 20+)

```powershell
cd D:\jivo\servidor
```

```powershell
npm install
```

```powershell
copy .env.example .env
```

Edita `.env`: pon `OPENAI_API_KEY` y un token largo en `DEVICE_TOKENS`. Después:

```powershell
npm start
```

## Pruebas

Sin OpenAI (usa un OpenAI simulado):

```powershell
npm test
```

Con OpenAI real, haciendo de robot desde el PC (con `npm start` en otra terminal):

```powershell
node --env-file=.env tools/probar_desde_pc.js ..\ROBOT_ASISTENTE\tools\out\TEST_IA.wav
```

El script muestra lo que oyó y dijo Jivo y los tiempos, y guarda la voz en `respuesta.wav`.

## Protocolo con el robot

Ruta `GET /robot` (WebSocket), cabecera `Authorization: Bearer <token>`. El detalle de los mensajes está al principio de `src/relay.js`.
`GET /salud` devuelve el estado del servidor.

## Producción

El servidor escucha HTTP en `PORT`. Ponlo detrás de HTTPS (Cloud Run, Fly.io o un VPS con Caddy) para que el robot conecte por `wss://`.

**Niños menores de 13 años:** OpenAI exige activar la retención de datos cero (Zero Data Retention) en la organización antes de usar la API con ellos. Solicítala a OpenAI.
