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
- descarta los turnos de ruido: si la transcripción sale sin letras, o con una confianza media menor que `MIN_CONFIDENCE` (0,6 por defecto), no responde y los borra de la sesión;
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

Probar la personalidad y las actividades en modo texto (OpenAI real, sin robot):

```powershell
node --env-file=.env tools/probar_personalidad.js "actividad"
```

## Actividades

El niño las pide hablando ("juguemos a las sumas", "cuéntame un cuento", "pon música para bailar"). Hay cinco categorías: cuentos, juegos, educación, música y dinámicas.

- `src/actividades/catalogo.js`: la lista de actividades. Cada una tiene `id`, `categoria`, `nombre`, `pedidos` (frases con que el niño la pide), `reglas` (instrucciones para la IA), `puntos`, `rondas` y, si quiere, `audios`.
- `src/actividades/motor.js`: guarda la actividad en curso, los puntos, las preguntas y respuestas, y ajusta la dificultad (niveles 1 a 5): sube tras 3 aciertos seguidos y baja tras 2 fallos seguidos. Su estado se guarda en la memoria de cada robot.
- La IA lo usa con tres funciones que resuelve el servidor: `empezar_actividad`, `anotar_respuesta` y `terminar_actividad`. El contenido (preguntas, cuentos, retos) lo genera la IA en el momento.

**Añadir una actividad:** agrega una entrada en `ACTIVIDADES` de `catalogo.js` y ejecuta `npm test`. El prompt y las funciones la incluyen solos.

### Audios (música, animales, efectos)

`src/musica/audios.js` reúne la biblioteca. Las categorías son `bailar`, `relajarse`, `animales` y `efectos`.

- Los audios que trae Jivo son **propios**: se generan por síntesis en `src/musica/composiciones.js`, sin grabaciones de terceros.
- Para añadir música propia, de dominio público o con licencia, pon un WAV en `servidor/audios/<categoria>/<id>.wav`. Acepta cualquier frecuencia, mono o estéreo, y lo convierte a 16 kHz mono. Si el archivo tiene el mismo `id` que un audio generado, lo sustituye. Los audios se cortan a 90 s.

La IA los reproduce con `reproducir_audio`. El robot pide el audio con `{"type":"music","id"}`. El servidor responde:

1. `music_start{id,face,ms}`;
2. el audio PCM en binario;
3. `music_end{status}`.

Si el robot envía `cancel`, el audio se para.

## Protocolo con el robot

Ruta `GET /robot` (WebSocket), cabecera `Authorization: Bearer <token>`. El detalle de los mensajes está al principio de `src/relay.js`.
`GET /salud` devuelve el estado del servidor.

## Producción

El servidor escucha HTTP en `PORT`. Ponlo detrás de HTTPS (Cloud Run, Fly.io o un VPS con Caddy) para que el robot conecte por `wss://`.

**Niños menores de 13 años:** OpenAI exige activar la retención de datos cero (Zero Data Retention) en la organización antes de usar la API con ellos. Solicítala a OpenAI.
