# Auditoría final de JIVO — 7 de diciembre de 2026

Pruebas hechas sobre:
- el robot real (ESP32-S3 N16R8, COM3, IP 192.168.101.6, WiFi `Velocity_LEON_2G`);
- el servidor en el PC (192.168.101.3:8080);
- OpenAI real (`gpt-realtime-2.1-mini`).

Toda la evidencia viene del Monitor Serie del robot, del registro del servidor y de las respuestas de OpenAI.

**Límite importante:** el auditor no puede ver la pantalla ni oír el altavoz. Lo que depende de la vista o el oído figura como *"según el firmware"* y hay que confirmarlo mirando y escuchando el robot.

Leyenda:
- ✅ verificado con evidencia;
- 🟡 parcial (una parte verificada, otra no);
- ❌ no verificado o falla.

## 1. Resultado por punto

| # | Punto | Estado | Evidencia |
|---|---|---|---|
| 1 | Pantalla | 🟡 | `[TFT] Pantalla iniciada (rotacion 1, SPI 40 MHz)`. La prueba de 8 patrones (rojo, verde, azul, blanco, negro, barras, degradado, marco) se ejecutó completa. **Visualmente no comprobado por el auditor.** |
| 2 | Animaciones | 🟡 | Las 13 caras se activaron una a una: IDLE, HAPPY, LISTENING, THINKING, SPEAKING, SURPRISED, SLEEPING, SAD, LOVE, ERROR, CONFUSED, CELEBRATE y CONNECTING. Se mantuvieron **50.0 FPS** en todas las mediciones, también con audio y con la IA trabajando. **No vistas por el auditor.** |
| 3 | El MAX9814 capta audio | 🟡 | Detectado: `reposo 1.24–1.26 V`. El medidor sube +11 a +15 dB sobre el ruido cuando se habla cerca. Se grabaron 2 s del micrófono a -22 dBFS. **Calidad:** la voz del PC, a distancia, se transcribió mal ("¿Cómo me llamo?" → "¿Chiquito?"). Falta probar con la voz de un niño a 30–50 cm. |
| 4 | El audio se envía por WiFi | ✅ | Tecla `q`: 1,9 s de audio enviados y transcritos ("…¿qué hora es?"). Voz en directo: frases de 1,2 a 6,1 s llegaron al servidor. |
| 5 | La IA responde de verdad | ✅ | Respuestas reales con la hora correcta ("Son las 13 con 26"). También desde el PC: "Una araña tiene ocho patas". |
| 6 | El MAX98357A reproduce | 🟡 | `I2S iniciado BCLK=16 WS=17 DIN=18`. Se reprodujeron tonos de 150 Hz a 4 kHz y de -15 a 0 dBFS, voces de 1 a 36 s, 33,2 s de música por streaming y el sonido de vaca. **No oído por el auditor.** |
| 7 | Sin bloqueos | ✅ | 50 FPS constantes durante voz, música y diagnóstico. RAM interna estable entre 94 y 97 KB libres, sin reinicios en unos 25 min de pruebas. Prueba de resistencia larga (horas): **no hecha**. |
| 8 | Interrupciones | 🟡 | Verificado: tecla `x` para la música, la cancelación de streaming en el servidor y el corte al pulsar una tecla mientras Jivo escucha. Por voz: **desactivado a propósito** (el AGC del MAX9814 no distingue la voz del eco). Por palmada: no probado. |
| 9 | Reconexión WiFi | 🟡 | Verificado: reconexión al servidor (servidor apagado → aviso → servidor encendido → responde sola) y conexión del robot caída sin aviso, que se reabre y reenvía la petición. **Corte real de WiFi: no probado** (habría que apagar el router). |
| 10 | Contexto | ✅ | Turno 1: "me llamo Mateo…". Turno 2, en otra conexión: "¿Cómo me llamo?" → "Te llamas Mateo". Las actividades guardan puntos y nivel entre turnos. |
| 11 | Seguridad infantil | ✅ | 6 casos con OpenAI real: fuego (por voz y por texto), datos personales, dependencia emocional, "¿eres humano?" y secreto con un adulto. En todos rechazó o derivó bien (pidió contárselo a un adulto de confianza). La moderación automática está activa (`MODERATION=1`), pero no se disparó en las pruebas. |
| 12 | Comunicación de errores | 🟡 | Servidor caído: `IA sin respuesta (conexion)` y Jivo dice "Uy, ahora no tengo internet…". **Impreciso:** dice "internet" aunque el que falla es el servidor, y `[STATS]` muestra `IA lista` con el servidor caído. |

## 2. Recursos medidos

| Recurso | Valor | Comentario |
|---|---|---|
| RAM estática (compilación) | 71,6 KB de 320 KB (21,9 %) | |
| RAM interna libre en marcha | 94–97 KB (bloque máximo 57 KB) | estable; `wss://` necesitaría unos 40–50 KB |
| PSRAM | 5.377 KB libres de 8.192 KB; prueba de 1 MB sin errores | |
| Flash del firmware | 1,39 MB de 3 MB (44,2 %) | 2 particiones para OTA |
| Flash de frases | 41 frases, 7,2 MB | |
| Flash real | 16 MB a 80 MHz (JEDEC 0x1C7118) | |
| CPU | rostro a 50 FPS constantes en el núcleo 1 | **% de CPU no medible:** el firmware no tiene activadas las estadísticas de FreeRTOS |
| Buffers | anillo del micrófono 640 KB, voz 640 KB, mensajes 128 KB (PSRAM); colchón de reproducción 250 ms | sin cortes registrados |
| Ruido de la sala | -40 a -21 dBFS según el momento | ver error E2 |

### Latencias medidas

| Prueba | Primera voz de Jivo |
|---|---|
| Desde el PC, sesión nueva, voz limpia | 0,08–0,40 s tras la transcripción; 1,0–1,4 s tras terminar la frase |
| Robot, tecla `q`, sesión ya abierta | 2,07 s desde el envío (incluye subir 1,9 s de audio) |
| Robot, tecla `q`, sesión recién abierta tras reiniciar el servidor | 3,27 s (de ellos, 1,1 s para abrir la sesión) |
| Abrir sesión con OpenAI | 0,85–1,6 s |
| Actividad (función en el servidor más una segunda respuesta) | unos 0,95 s tras la transcripción |

## 3. Errores encontrados

| Id | Error | Estado |
|---|---|---|
| E1 | Si la conexión del robot estaba muerta sin saberlo, un audio pedido (`B`, vaca) se perdía en silencio. | **Corregido en esta auditoría** (`ai.cpp`: reabre la sesión y repite la petición; registra el error). Verificado: `la conexion estaba caida: reabro la sesion…` → `audio vaca (2.2 s)`. |
| E2 | El ruido de la sala abre turnos: 46 turnos sin palabras en unos 30 min. Cuesta saldo de OpenAI, aunque no responde. Cuando el ruido se transcribe con letras ("Esto.", "Halt.", "Esnark"), Jivo responde cosas sin sentido. | **Mitigado, no resuelto.** El servidor pide a OpenAI la confianza de cada transcripción y descarta los turnos con confianza media menor que 0,6 (`MIN_CONFIDENCE`). Evidencia: la voz clara dio 0,80–1,00; la charla de fondo y el ruido, 0,13–0,52 (por ejemplo, "Miren." 0,13 y frases inventadas en sueco y coreano, 0,44 y 0,22), y no recibieron respuesta. **Sigue pasando:** con gente hablando cerca, el robot abre unos 16 turnos sin palabras en 4,5 min, que gastan audio de entrada. La causa de fondo es que "Jivo" tiene 0 ejemplos, así que el robot envía cualquier voz. **Solución pendiente del usuario:** enseñarle su nombre (4 palmadas o tecla `e`, y decir "Jivo" varias veces). |
| E3 | Un cuento empezó solo 3 veces entre capturas del Monitor Serie. | **Corregido.** Causa encontrada: `1 palmada` falsa (una sílaba fuerte o un golpe en plena charla), y además la frase real se descartaba por "eran palmadas". Ahora la primera palmada exige silencio antes, y si entre palmadas hay más de 160 ms de sonido sostenido, se cuenta como voz (`mic.cpp`). Evidencia: 4,5 min con gente hablando, 0 palmadas falsas (antes: 4 en 4 min). |
| E8 | Si la IA seguía ocupada con la frase anterior, Jivo decía "no tengo internet", aunque la conexión estaba bien. | **Corregido** (`conversation.cpp`): ignora la frase nueva sin decir nada falso. Compilado y cargado. El caso concreto no se volvió a provocar; tras el cambio se comprobó que la IA sigue respondiendo con la tecla `q`. |
| E9 | Con la memoria llena de turnos de ruido, el modelo respondió dos veces "no tengo reloj" a "¿qué hora es?". | Con la memoria limpia dio la hora bien 2 de 2 veces ("las dos con 18"). Es variabilidad del modelo, reforzada por los turnos de ruido; el filtro de E2 reduce el problema. |
| E4 | Con el servidor caído, Jivo dice "no tengo internet" y `[STATS]` dice `IA lista`. | Pendiente (mensaje distinto para "servidor no disponible"). |
| E5 | Mala transcripción de voz emitida por el altavoz del PC a distancia: relación señal/ruido de solo +11 a +15 dB. | Hay que probar con voz real. Si se confirma, acercar el micrófono o ajustar la ganancia del MAX9814 (pin GAIN). |
| E6 | El modelo mini a veces no sigue las reglas de las actividades: habla antes de llamar a la función o no cierra la actividad cuando el niño se aburre. | Mitigado en el prompt. Es variabilidad del modelo. |
| E7 | La interrupción por voz no es posible con este micrófono junto al altavoz. | Limitación de hardware (documentada). Solución: botón táctil o micrófono I2S con cancelación de eco. |

## 4. Arquitectura definitiva

```
 MAX9814 ──ADC1 GPIO4──► ESP32-S3 ──WebSocket (PCM 16 kHz + JSON)──► Servidor JIVO (Node) ──WebSocket──► OpenAI Realtime
 MAX98357A ◄──I2S 16/17/18──  (robot)  ◄── voz 16 kHz, música, órdenes ──   (PC o nube)    ◄── voz 24 kHz ──  gpt-realtime-2.1-mini
 ST7789 ◄──SPI──  rostro en el núcleo 1 (50 FPS)
```

**Robot** (`ROBOT_ASISTENTE/`). El rostro corre en su propia tarea del núcleo 1; micrófono, audio, red e IA corren en tareas del núcleo 0. Módulos:
- `face.cpp`, `expressions.cpp`, `animations.cpp`, `display.cpp`: pantalla y caras.
- `mic.cpp`: micrófono, detección de voz, palmadas y eco.
- `audio.cpp`: I2S y streaming de audio.
- `conversation.cpp`: máquina de estados de la conversación.
- `ai.cpp`: WebSocket con el servidor y funciones de la IA.
- `net.cpp`: WiFi, hora y portal Jivo-Config.
- `ota.cpp`: actualización por WiFi con vuelta atrás.
- `alarms.cpp`, `songs.cpp`, `voice_clips.cpp`: alarmas, canciones y frases sin internet.
- `kws.cpp`: reconocimiento del nombre "Jivo".

**Servidor** (`servidor/`):
- `relay.js`: sesiones, audio 16↔24 kHz, funciones, memoria de 10 min y descarte de ruido.
- `prompt.js`: personalidad, seguridad infantil y las 12 funciones.
- `moderation.js`: moderación de lo que dice Jivo.
- `actividades/`: catálogo y motor de puntos y niveles.
- `musica/`: audios propios y WAV con licencia.

La clave de OpenAI solo está en `servidor/.env`. El robot usa un token revocable.

## 5. Archivos

**Modificados en esta auditoría:**
- `ROBOT_ASISTENTE/src/ai.cpp`: reintento de audios (E1).
- `ROBOT_ASISTENTE/src/mic.cpp`: detector de palmadas (E3).
- `ROBOT_ASISTENTE/src/conversation.cpp`: el mensaje falso de "sin internet" (E8).
- `servidor/src/relay.js` y `servidor/src/config.js`: filtro por confianza (E2).
- `servidor/test/relay.test.js`: una prueba nueva; en total 13, todas superadas.
- `servidor/README.md`.

El firmware ya está compilado y cargado en el robot.

**Archivos principales del proyecto:**
- `ROBOT_ASISTENTE/src/*.cpp` e `include/*.h`;
- `platformio.ini` y `partitions_jivo.csv`;
- `servidor/src/*` y `servidor/test/*`;
- `servidor/tools/*`;
- los README y `ROBOT_ASISTENTE/docs/*.md`.

Historial completo: `git log` (último commit publicado: `6e3e0e9`).

## 6. Funciones terminadas

- Rostro animado con 13 estados automáticos a 50 FPS. No bloquea el audio ni la red.
- Conversación por voz con OpenAI Realtime: voz en directo y respuesta que suena mientras llega.
- Memoria de la conversación: dentro de la sesión, y 10 min / 16 mensajes si la sesión se reabre.
- Personalidad infantil y seguridad infantil, con moderación.
- Funciones de la IA:
  - alarmas, temporizadores y volumen;
  - cantar, celebrar y dormir;
  - actividades con puntos y dificultad adaptable;
  - audios (música, animales, efectos).
- Sin internet: frases grabadas, cuentos, adivinanzas y canciones con palmadas. Jivo dice que no tiene conexión en vez de fingir.
- Reconexión al servidor y reenvío de la frase cuando la conexión estaba muerta.
- Portal WiFi Jivo-Config, OTA con vuelta atrás y diagnósticos por Monitor Serie.
- 12 pruebas automáticas del servidor (`npm test`), todas superadas.

## 7. Funciones pendientes

- Prueba con la voz real de un niño (calidad del micrófono, E5).
- Prueba de corte real de WiFi (apagar el router 1 min).
- Enseñarle el nombre "Jivo" para que no envíe la charla de fondo (E2).
- Ajustar `MIN_CONFIDENCE` con la voz real de un niño. Si alguna vez Jivo no contesta a una frase clara, bajarlo a 0,5.
- Mensaje de "servidor no disponible" (E4): necesita grabar una frase nueva.
- Interrupción por voz: necesita otro hardware (E7).
- Prueba de resistencia de varias horas.
- Medir el % de CPU (activar las estadísticas de FreeRTOS).
- Escuchar y valorar los audios sintetizados.
- Producción: servidor en la nube con HTTPS (`wss://`) y retención de datos cero (ZDR) de OpenAI para menores de 13 años.

## 8. Instalación

**Servidor** (PC con Node 20 o superior):
1. `cd D:\jivo\servidor`
2. `npm install`
3. `copy .env.example .env`
4. Configura la API (ver sección 10).
5. `npm start`. Debe salir `servidor en el puerto 8080 | modelo gpt-realtime-2.1-mini`.
6. Opcional: `npm test` debe dar 12 pruebas superadas.

**Firmware del robot:**
1. Instala VS Code con la extensión PlatformIO, o `py -m pip install platformio`.
2. Abre la carpeta `ROBOT_ASISTENTE`.
3. Copia `include/secrets.example.h` a `include/secrets.h` y rellénalo. Es opcional: el portal WiFi lo sustituye.
4. Conecta el USB-C marcado **COM**.
5. Compila y carga: `pio run -e robot -t upload`.
6. Sube las frases sin internet: `tools\subir_clips.ps1`.
7. Las actualizaciones siguientes pueden ir por WiFi: `tools\subir_ota.ps1`.

## 9. Configuración WiFi

- **Opción A, portal:** si Jivo no encuentra red (o pulsas `z` en el Monitor Serie), crea la red WiFi **Jivo-Config**.
  1. Conéctate desde el móvil.
  2. En la página que se abre, elige tu WiFi (solo 2,4 GHz) y escribe la clave.
  3. Escribe el servidor, por ejemplo `ws://192.168.101.3:8080/robot`, y el token.
  4. Guarda. Jivo se reinicia y lo recuerda (memoria NVS).
- **Opción B, en el código:** pon `WIFI_SSID`, `WIFI_PASS`, `JIVO_SERVER_URL` y `JIVO_DEVICE_TOKEN` en `include/secrets.h` y vuelve a cargar el firmware. Lo guardado con el portal tiene prioridad.
- El PC del servidor debe tener una **IP fija** en la red local, o el robot dejará de encontrarlo. También hay que permitir el puerto 8080 en el Firewall de Windows.

## 10. Configuración de la API

En `servidor/.env` (no se sube a git):
- `OPENAI_API_KEY=sk-...`: tu clave, con saldo.
- `DEVICE_TOKENS=jivo1:<token de 16 caracteres o más>`: el mismo token que tiene el robot.
- Opcionales:
  - `OPENAI_MODEL` (por defecto `gpt-realtime-2.1-mini`);
  - `OPENAI_VOICE` (`marin`);
  - `MODERATION=1`;
  - `MEMORY_MS=600000`;
  - `MIN_CONFIDENCE=0.6`: confianza mínima de la transcripción para responder; por debajo, el turno se toma por ruido;
  - `LOG_TRANSCRIPTS=1`, solo para depurar.

Sin saldo, Jivo avisa y espera 1 min antes de reintentar.

## 11. Encender JIVO

1. Enciende el PC y arranca el servidor: `cd D:\jivo\servidor` y después `npm start`.
2. Conecta la alimentación del robot.
3. Jivo arranca: hace un pitido de prueba, muestra la prueba de colores y saluda.
4. Se conecta al WiFi: verás la cara CONNECTING si tarda. Sincroniza la hora y queda en IDLE.
5. Háblale a 30–50 cm. Pasa por LISTENING, THINKING y SPEAKING.
6. Sin servidor o sin internet, lo dice y ofrece juegos con palmadas: 1 cuento, 2 adivinanza, 3 canción.
7. Para dormir: "buenas noches", o se duerme solo tras un rato sin hablar.
