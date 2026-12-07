# ROBOT ASISTENTE — Rostro animado

Firmware del rostro animado del robot asistente infantil.
**ESP32-S3-N16R8** + pantalla IPS **1.14" 135×240** por SPI (controlador **ST7789, confirmado** en hardware con la prueba de colores: inversión 1, RGB, offset 52/40, rotación 1).

---

## 1. Estructura del proyecto

```
ROBOT_ASISTENTE/
├── platformio.ini          Configuración de la placa (16 MB Flash, 8 MB PSRAM OPI)
├── include/
│   ├── pins.h              Pinout físico confirmado (NO modificar)
│   ├── config.h            Parámetros del panel, FPS, demo (sobrescribibles con -D)
│   ├── display.h           Capa de pantalla: LovyanGFX + framebuffer
│   ├── display_test.h      Prueba de colores/geometría
│   ├── animations.h        Suavizado, easing, parpadeo, generador de "habla"
│   ├── expressions.h       Enum Expression + definición de cada expresión
│   ├── face.h              API pública: face::begin(), setExpression(...)
│   └── diagnostics.h       Verificación de Flash / PSRAM
├── src/
│   ├── main.cpp            Arranque, demo automática, comandos serie
│   ├── display.cpp
│   ├── display_test.cpp
│   ├── animations.cpp
│   ├── expressions.cpp     Tabla de expresiones (forma, color, mirada, parpadeo)
│   ├── face.cpp            Motor de render (tarea FreeRTOS propia)
│   └── diagnostics.cpp
└── lib/                    (vacío, para futuros módulos propios: audio, ia, ...)
```

### Arquitectura

```
 loop() / tareas futuras (audio, IA, red)
          │  setExpression(LISTENING), face::setAudioLevel(x) ...
          ▼  (peticiones atómicas, seguras entre tareas)
 ┌─────────────────────── tarea "face" (core 1, 50 FPS) ───────────────────────┐
 │ expressions (datos) → interpolación → parpadeo/mirada/extras → framebuffer  │
 │                                                    → SPI + DMA → ST7789     │
 └─────────────────────────────────────────────────────────────────────────────┘
```

- El sistema gráfico **no depende** de audio ni IA: estos solo llaman a `setExpression()`.
- Sin `delay()` en la lógica: todo usa `millis()`/`dt`; la tarea de render usa `vTaskDelayUntil` para mantener un ritmo fijo y ceder la CPU.
- **Sin parpadeo**: cada frame se dibuja completo en un framebuffer (240×135×16 bit = 64.8 KB) y se envía de una vez por SPI+DMA.
- El framebuffer va en **RAM interna** (DMA directo, más rápido). La **PSRAM** (8 MB) queda libre para lo que la necesita de verdad: buffers de audio, respuestas de la IA, cuentos, etc. Si alguna vez faltara RAM interna, el framebuffer pasa solo a PSRAM.
- **Core 0** queda libre para WiFi, audio e IA.

---

## 2. Bibliotecas y versiones

| Componente | Versión |
|---|---|
| PlatformIO Core | 6.2.0 |
| Plataforma `espressif32` | 8.0.0 (Arduino-ESP32 core 3.3.x, ESP-IDF 5.5) |
| `lovyan03/LovyanGFX` | 1.2.36 |

PlatformIO descarga todo automáticamente la primera vez (`lib_deps`).
Nota: LovyanGFX 1.2.7 y anteriores **no compilan** con ESP-IDF 5.5; por eso se fija la 1.2.36.

### Configuración de memoria (en `platformio.ini`)

La definición `esp32-s3-devkitc-1` viene de fábrica como **8 MB sin PSRAM**, así que se sobrescribe:

| Ajuste | Valor | Motivo |
|---|---|---|
| `board_upload.flash_size` | 16MB | Flash del N16R8 |
| `board_build.partitions` | `partitions_jivo.csv` | 2 × 3 MB app (OTA) + 8 MB frases + 1.9 MB datos |
| `board_build.arduino.memory_type` | `qio_opi` | Flash Quad + **PSRAM Octal** (R8) |
| `-DBOARD_HAS_PSRAM` | — | Habilita la PSRAM en el core Arduino |

Verificado al compilar: la imagen lleva "Flash size: 16MB" y la variante `qio_opi` activa `CONFIG_SPIRAM_MODE_OCT` a 80 MHz.
Al arrancar, el firmware **comprueba en el chip real** el tamaño de la flash (ID JEDEC) y la PSRAM, y escribe y verifica 1 MB en PSRAM.

---

## 3. Instalación

1. Instala **Visual Studio Code**.
2. En VS Code → Extensiones → instala **PlatformIO IDE**. Reinicia VS Code.
3. `File → Open Folder…` → abre la carpeta **`ROBOT_ASISTENTE`** (la que contiene `platformio.ini`).
4. Espera a que PlatformIO termine de configurar el proyecto (barra inferior). La primera compilación descarga la plataforma y LovyanGFX y tarda varios minutos.

---

## 4. Puerto COM y USB-C

La placa tiene **dos USB-C**:

| Conector (serigrafía) | Qué es | Entorno PlatformIO |
|---|---|---|
| **COM** / UART | Conversor USB-serie (CH343 / CP2102) | `robot` (**recomendado**) |
| **USB** | USB nativo del ESP32-S3 | `robot_usb` |

**Recomendado:** usa el conector **COM** con el entorno `robot`.

Si Windows no reconoce la placa: instala el driver **CH343** (WCH) o **CP210x** (Silicon Labs), según el chip que lleve la placa.

Para ver qué puerto COM tiene:

```powershell
pio device list
```

O en *Administrador de dispositivos → Puertos (COM y LPT)*: aparece como "USB-SERIAL CH343 (COMx)" o "Silicon Labs CP210x (COMx)".
Con el conector **USB** nativo aparece como "Dispositivo serie USB (COMx)".

PlatformIO detecta el puerto solo. Si hay varios, fíjalo en `platformio.ini`, dentro de `[env:robot]`:

```ini
upload_port  = COM5
monitor_port = COM5
```

---

## 5. Compilar, cargar y monitorizar

En VS Code: barra inferior de PlatformIO → selecciona el entorno **`env:robot`** → ✓ (Build) → → (Upload) → 🔌 (Serial Monitor).

O desde una terminal en la carpeta `ROBOT_ASISTENTE`:

```powershell
pio run -e robot
```

```powershell
pio run -e robot -t upload
```

```powershell
pio device monitor -e robot
```

Si la carga falla con "Failed to connect": mantén pulsado **BOOT**, pulsa y suelta **RST**, suelta **BOOT** y repite la carga. Tras cargar, pulsa **RST**.

---

## 6. Qué verás al arrancar

### 6.1 Diagnóstico (Monitor Serie, 115200)

```
Chip            : ESP32-S3 rev 0, 2 nucleos @ 240 MHz
Flash config.   : 16 MB @ 80 MHz
Flash real      : 16 MB (JEDEC ID 0x....18)
PSRAM           : OK  total 8191 KB, libre 8189 KB
PSRAM test      : OK  (1024 KB escritos y verificados en .. ms, 0 errores)
```

Si dice `PSRAM : NO DETECTADA` o `Flash real` distinto de 16 MB, avísame antes de seguir.

### 6.2 Prueba de pantalla (~12 s)

En la pantalla y por Serial, en este orden:

| Paso | Deberías ver |
|---|---|
| 1 | Pantalla **ROJA**, texto "ROJO" en blanco |
| 2 | Pantalla **VERDE**, texto negro |
| 3 | Pantalla **AZUL**, texto blanco |
| 4 | Pantalla **BLANCA**, texto negro |
| 5 | Pantalla **NEGRA**, texto blanco |
| 6 | 8 barras: blanco, amarillo, cian, verde, magenta, rojo, azul, negro |
| 7 | Degradados rojo / verde / azul / gris, de oscuro (izq.) a claro (der.) |
| 8 | Marco blanco de 1 px **completo** en los 4 bordes + esquinas: rojo (sup-izq), verde (sup-der), azul (inf-izq), blanco (inf-der) |

### 6.3 Demostración automática

Luego recorre todas las expresiones, 6 s cada una:
IDLE → HAPPY → LISTENING → THINKING → SPEAKING → SURPRISED → SAD → LOVE → ERROR → CONFUSED → CELEBRATE → CONNECTING → SLEEPING → (repite).

Cada 5 s se imprime: `[STATS] 50.0 FPS | frame ... us | ...`

---

## 7. Verificar el controlador de pantalla

La pantalla no tiene MISO, así que no se puede leer el ID del controlador. Se verifica **visualmente** con la prueba de colores. Fíjate en lo que ves:

| Síntoma | Causa | Solución |
|---|---|---|
| Colores en negativo (NEGRO se ve blanco, ROJO se ve cian) | Inversión | Pulsa **`i`** en el Monitor Serie para probar al momento. Si así queda bien, pon `-DTFT_INVERT=0` en `build_flags` |
| Rojo y azul intercambiados | Orden RGB/BGR | `-DTFT_RGB_ORDER=1` |
| Falta una línea del marco o hay una franja de "ruido" en un borde | Offset del panel | Prueba `-DTFT_OFFSET_X=53` (y/o `-DTFT_OFFSET_Y=40`) |
| Imagen al revés | Rotación | `-DTFT_ROTATION=3` |
| Pantalla negra (se ilumina pero no dibuja) o "nieve" | Controlador distinto o cableado | Revisa SCL=12, SDA=11, CS=10, DC=8, RES=9. Puede ser otro controlador (p. ej. ST7735): avísame |
| Pantalla totalmente apagada | Alimentación | BLK y VCC deben estar a 3V3 |
| Imagen inestable / puntos sueltos | Velocidad SPI | `-DTFT_SPI_FREQ=20000000` |

Ejemplo de cómo añadir ajustes en `platformio.ini`:

```ini
[env:robot]
build_flags =
    ${env.build_flags}
    -DARDUINO_USB_CDC_ON_BOOT=0
    -DTFT_INVERT=0
```

**El controlador queda confirmado como ST7789** si los 8 pasos se ven exactamente como en la tabla del apartado 6.2.

---

## 8. Comandos del Monitor Serie

| Tecla | Acción |
|---|---|
| `0`…`9` | 0 IDLE, 1 HAPPY, 2 LISTENING, 3 THINKING, 4 SPEAKING, 5 SURPRISED, 6 SLEEPING, 7 SAD, 8 LOVE, 9 ERROR (10 CONFUSED, 11 CELEBRATE y 12 CONNECTING con `n`) |
| `n` | Siguiente expresión |
| `d` | Activar / detener la demo automática |
| `t` | Repetir la prueba de pantalla |
| `i` | Invertir colores del panel |
| `p` | Diagnóstico de Flash / PSRAM |
| `h` | Ayuda |
| `a` | Tono de prueba de 440 Hz durante 2 s (pone SPEAKING; la boca sigue al sonido) |
| `x` | Parar el audio |
| `+` / `-` | Subir / bajar volumen (pasos de 3 dB) |
| `b` / `B` | Pedir al servidor la música `baile_robot` / el sonido `vaca` (prueba de audios) |

Al arrancar suena un pitido de prueba de 1 s (`AUDIO_BOOT_BEEP`). El audio vive en `src/audio.cpp` (tarea en el core 0); ver `docs/AUDIO.md`.

---

## 9. Expresiones

| Expresión | Ojos | Animación propia |
|---|---|---|
| **IDLE** | Turquesa, redondeados, con brillo | Mira alrededor, parpadeo natural (a veces doble), respiración |
| **HAPPY** | Arcos sonrientes "^ ^" | Saltitos y mejillas sonrosadas |
| **LISTENING** | Más grandes, cabeza ladeada | Barras de sonido (reaccionan a `setAudioLevel`) |
| **THINKING** | Entornados, mirando arriba | La mirada va de un lado a otro, puntos "· · ·" |
| **SPEAKING** | Amables, ligera sonrisa | Boca animada (sílabas automáticas o `setMouthLevel`) |
| **SURPRISED** | Muy grandes y redondos | Efecto "pop" al aparecer, boquita en "o" |
| **SLEEPING** | Cerrados en arco "‿", tenues | Respiración lenta, "z z z" flotando |
| **SAD** | Párpado exterior caído, azul suave | Mirada abajo, lagrimita que cae despacio |
| **LOVE** | Se convierten en corazones rosas | Latido doble, corazoncitos que suben, mejillas |
| **ERROR** | Ámbar (nunca rojo), asimétricos | Mirada confundida y un "?" flotando |
| **CONFUSED** | Ceja levantada, un ojo más pequeño | Mirada de lado a lado, "?" que se balancea, boca ondulada |
| **CELEBRATE** (= **EXCITED**) | Arcos "^ ^" grandes y brillantes | Saltos, confeti de colores, sonrisa abierta |
| **CONNECTING** | Algo entornados, celeste | La mirada recorre de lado a lado; WiFi grande con ondas que se llenan |

Todas las transiciones son suaves (forma, color y posición se interpolan).
Para ajustar una expresión, edita su fila en `src/expressions.cpp`.

### Cuándo cambia sola

| Qué pasa | Cara | Dónde |
|---|---|---|
| Detecta voz | LISTENING | `conversation.cpp` |
| Envía la frase a la IA | THINKING | `conversation.cpp` |
| Llega la voz de la IA | SPEAKING (ojos según el tono: alegre, curioso, tranquilo...) | `conversation.cpp`, `ai.cpp` |
| Termina de hablar | LISTENING unos segundos (espera respuesta) y luego IDLE | `conversation.cpp` |
| El niño gana un juego o logra algo (la IA llama a `celebrar`) | EXCITED con confeti | `ai.cpp`, `conversation.cpp` |
| No entendió | CONFUSED | `conversation.cpp` |
| Sin internet o sin saldo | SAD (y lo dice) | `conversation.cpp` |
| Se cae el WiFi y Jivo está libre | CONNECTING; al volver, HAPPY un momento. Tras 20 s sin red vuelve a IDLE con el aviso pequeño de la esquina | `main.cpp` (`updateNetIcon`) |
| "Buenas noches" | SLEEPING | `conversation.cpp` |
| Falla una actualización por WiFi | ERROR | `ota.cpp` |

El rostro se dibuja en su propia tarea (core 1, 50 FPS); micrófono, audio, WiFi e IA van en el core 0, así que ninguna animación los frena.

---

## 10. Uso desde otros módulos (integración futura)

```cpp
#include "face.h"

face::begin();                 // una vez, en setup()

setExpression(LISTENING);      // el micrófono empieza a escuchar
face::setAudioLevel(0.7f);     // nivel del micrófono 0..1 (opcional)

setExpression(THINKING);       // esperando a la IA

setExpression(SPEAKING);       // el TTS empieza a hablar
face::setMouthLevel(env);      // envolvente de la voz 0..1 (opcional)
face::setMouthLevel(-1);       // volver a la animación automática

setExpression(HAPPY);          // respuesta divertida
setExpression(EXCITED);        // celebracion (igual que CELEBRATE)
setExpression(CONNECTING);     // buscando WiFi
setExpression(IDLE);           // inactivo
face::getExpression();         // la cara actual (o la que se acaba de pedir)

face::lookAt(0.8f, 0);         // mirar a la derecha (p. ej. hacia una voz)
face::clearLook();
```

Todas estas funciones son **seguras desde cualquier tarea o core**.
Para empezar a integrar, desactiva la demo con `-DDEMO_AUTO_START=0` y, si quieres, la prueba de arranque con `-DRUN_DISPLAY_TEST_ON_BOOT=0`.
Para reconocimiento de voz local (ESP-SR) en el futuro existe la tabla `esp_sr_16.csv` para 16 MB.

---

## Documentación de las funciones de Jivo

| Documento | Contenido |
|---|---|
| [docs/IA.md](docs/IA.md) | **Asistente con IA**: palabra "Jivo", órdenes por voz, servidor de JIVO + OpenAI, alarmas, privacidad |
| [docs/JIVO.md](docs/JIVO.md) | Juegos sin internet (palmadas), cuentos, adivinanzas, canciones, cara al hablar, frases |
| [docs/MICROFONO.md](docs/MICROFONO.md) | Conexión y ajuste del micrófono MAX9814 |
| [docs/AUDIO.md](docs/AUDIO.md) | Amplificador MAX98357A, altavoz, arquitectura de audio |

**Primer uso:** `tools\configurar_secretos.ps1` (clave de IA y WiFi) → cargar firmware → dar 4 palmadas y decir "Jivo" 5 veces.