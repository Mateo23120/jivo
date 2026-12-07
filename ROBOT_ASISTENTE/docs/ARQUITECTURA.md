# Arquitectura del cerebro de JIVO

```
 MAX9814 ──ADC1 GPIO4──► ESP32-S3 ──WebSocket (PCM 16 kHz + JSON)──► Servidor JIVO ──WebSocket──► OpenAI Realtime
 MAX98357A ◄──I2S 16/17/18── (robot)  ◄────── voz 16 kHz, textos ─────  (PC / nube)   ◄─ voz 24 kHz ─  gpt-realtime-2.1-mini
```

- **Robot** (`ROBOT_ASISTENTE/`): capta la voz, decide cuándo empieza y termina la frase, la envía mientras el niño habla, reproduce la respuesta y ejecuta las funciones (alarmas, canciones, volumen, dormir). **No guarda ninguna clave de IA**: solo la URL del servidor y su token (revocable).
- **Servidor** (`servidor/`, Node): autentica al robot, abre la sesión con OpenAI (la clave vive solo en `servidor/.env`), convierte 16↔24 kHz, aplica la personalidad y las reglas de seguridad infantil, modera lo que dice Jivo, ejecuta las funciones en el robot y **recuerda lo hablado** para retomar la charla si la sesión se reabre.
- **OpenAI**: `gpt-realtime-2.1-mini` (verificado en la documentación oficial el 2026-12-06: GA en `wss://api.openai.com/v1/realtime`, `session.update` con `type: "realtime"`, PCM solo a 24 kHz, sesiones de 60 min como máximo).

## Requisitos y dónde están

| # | Requisito | Cómo | Probado |
|---|---|---|---|
| 1 | GPT-Realtime-2.1-mini | `servidor/src/config.js` (modelo y voz `marin`), documentación verificada | sí, con saldo: conversación real con el robot (2026-12-07) |
| 2 | El servidor gestiona conexiones, sesiones, mensajes y audio | `servidor/src/relay.js`, `server.js` | `npm test` (7 pruebas) |
| 3 | Captura del MAX9814 por ADC1 GPIO4 | `src/mic.cpp`: ADC continuo por DMA (ADC1: funciona con WiFi; ADC2 no) | sí |
| 4 | Captura estable, PCM | 16 kHz, 12 bit → PCM 16 bit sin nivel de reposo, filtro 200–3500 Hz para el VAD, anillo de 20 s en PSRAM | sí |
| 5 | Detección de voz y fin de frase | VAD con ruido de fondo adaptativo: empieza con 60 ms de voz y termina tras 700 ms de silencio (`MIC_VAD_HANG_MS`). Frases de hasta 15 s | sí |
| 6 | Que el altavoz no active el micrófono | el micrófono se tapa mientras Jivo habla y 1 s después (eco y AGC) | sí |
| 7 | Respuesta por MAX98357A (I2S 16/17/18) | `src/audio.cpp`: la voz suena **mientras llega**, colchón de 250 ms | sí |
| 8 | Interrumpir a Jivo hablándole | **No es fiable con este hardware (medido)**: con el AGC del MAX9814 junto al altavoz, la voz del niño no se distingue del eco. Hecho: el corte en el robot y el recorte de la respuesta en OpenAI (`conversation.item.truncate`). Falta el disparador: botón táctil o un micrófono I2S lineal con cancelación de eco | corte y recorte sí; por voz desactivado |
| 9 | Reconexión y errores | WiFi con reintento y portal; la sesión se reabre sola; si un socket murió sin avisar, se reabre y se **reenvía la frase** desde el micrófono; sin saldo: aviso y 1 min sin reintentar | servidor reiniciado en plena prueba: sí |
| 10 | Conservar la conversación | la sesión de OpenAI recuerda todo mientras sigue abierta (3 min sin hablar en el robot, 60 min máx.); si se reabre, el servidor le pasa lo hablado (texto en RAM, 10 min, 16 mensajes) | `npm test` |
| 11 | Claves solo en el servidor | el robot usa un token propio; la clave de OpenAI nunca sale de `servidor/.env` | sí |
| 12 | La pantalla no se bloquea | rostro en el core 1 a 50 FPS; micrófono, audio, red e IA en tareas propias del core 0 | 50 FPS en todas las pruebas |

**Sin voz no se responde**: si la transcripción sale sin palabras (ruido, golpe, eco), el servidor corta la respuesta, para el audio del robot y borra ese turno de la sesión y de la memoria.

**Sin IA real no se finge**: si no hay WiFi o el servidor no responde, Jivo lo dice ("ahora no tengo internet") y ofrece los juegos sin internet (palmadas, cuentos, canciones). Antes respondía frases al azar como si hubiera entendido; se quitó.

## Límites medidos en el robot

| Recurso | Uso | Margen |
|---|---|---|
| RAM interna | 95 KB libres en marcha (WiFi, OTA, sesión abierta) | suficiente; `wss://` (TLS) necesita ~40–50 KB |
| PSRAM (8 MB) | anillo del micrófono 640 KB, voz de respuesta 640 KB, mensajes 128 KB | 5.3 MB libres |
| Flash (16 MB) | 2 firmwares de 3 MB (usa 1.4 MB), frases 7.2 MB, datos 1.9 MB | |
| CPU | rostro 50 FPS constantes con audio + IA a la vez | |
| ADC | ADC1 canal 3 a 16 kHz; MAX9814 con AGC (no lineal) | impide la cancelación de eco |
| WiFi | -20 a -26 dBm; subida 32 KB/s de voz (16 kHz; el servidor sube a 24 kHz) | ahorro de energía desactivado para menos latencia |
| I2S | 16 kHz, 16 bit, mono, DMA de 90 ms, paso alto 350 Hz para el altavoz de 1 W | |

**Latencia propia** (robot + servidor, con un OpenAI de prueba que responde al instante): **135 ms** desde que el niño deja de hablar hasta que suena la respuesta. Abrir sesión: 115–320 ms en la red local. Con OpenAI real (2026-12-07): la voz de Jivo empieza a los 1,4–1,6 s de terminar la frase.

## Probar cada módulo por separado

| Módulo | Prueba |
|---|---|
| Servidor (protocolo, audio, memoria, recorte, autenticación) | `cd servidor; npm test` |
| Servidor + OpenAI real desde el PC | `node tools/probar_desde_pc.js frase.wav` (necesita saldo) |
| Robot + servidor sin gastar saldo | `node tools/openai_falso.js` y el servidor con `OPENAI_REALTIME_URL=ws://127.0.0.1:9999`: responde con un **tono** (no es una conversación) para medir envío, reproducción y reconexión |
| Micrófono | tecla `m` (medidor: nivel, ruido, voz; con Jivo hablando, también el eco) |
| Altavoz | tecla `w` (tonos de diagnóstico) |
| Pantalla | prueba de colores al arrancar; teclas `0`–`9` y `n` (expresiones) |
| Frase de prueba a la IA | tecla `q` |
