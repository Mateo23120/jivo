# Audio del robot — MAX98357A por I2S

## 1. Hardware

| MAX98357A | ESP32-S3 | Nota |
|---|---|---|
| VIN | 5V | Pon un condensador de 100–470 µF entre VIN y GND, cerca del módulo |
| GND | GND | Masa común con el ESP32 |
| BCLK | GPIO 16 | |
| LRC / WS | GPIO 17 | |
| DIN | GPIO 18 | |
| SD | sin conectar | El amplificador queda **siempre activo** |
| GAIN | sin conectar | 9 dB |

Los pines 16/17/18 no chocan con la pantalla (8–12) ni con la PSRAM octal (35–37).

**Sobre el SD flotante:** según el fabricante del módulo, flotante puede seleccionar el canal izquierdo o la mezcla (L+R)/2. El firmware envía el audio mono **duplicado en L y R** (`I2S_STD_SLOT_BOTH`), así que suena igual en cualquier caso.

## 2. Formato de audio

| Uso | Frecuencia | Bits | Canales | Caudal |
|---|---|---|---|---|
| Voz, TTS y efectos (**estándar del robot**) | **16000 Hz** | 16 bit con signo, little-endian | Mono | 32 KB/s |
| Música (opcional) | 44100 Hz | 16 bit | Mono | 88 KB/s |

16 kHz es la frecuencia nativa de casi todos los servicios de TTS y de reconocimiento de voz, y sobra para la voz humana. Bus: I2S Philips estándar, ESP32 como maestro, sin MCLK.

## 3. Test mínimo (`test_apps/audio_tone/main.cpp`)

```powershell
pio run -e audio_test -t upload
```

```powershell
pio device monitor -e audio_test
```

Reproduce un tono de 440 Hz durante 2 s a −6 dBFS, cada 5 s. Comandos: `p` (tono ya), `s` (repetición on/off), `+` / `-` (volumen en pasos de 3 dB).

**Qué deberías oír:** un "la" limpio y estable, sin chasquido al empezar ni al terminar, y silencio total entre tonos.

| Síntoma | Causa probable |
|---|---|
| No suena nada | Cableado BCLK/WS/DIN, VIN sin 5V o altavoz mal conectado |
| Suena distorsionado o "rasposo" | Volumen demasiado alto (baja con `-`) o fuente de 5V débil (USB del PC): añade el condensador |
| Zumbido o siseo de fondo constante | Masa: GND del amplificador al mismo punto que el ESP32, cables cortos |
| Pop al encender la placa | Normal sin SD controlado (ver §5) |

## 4. Arquitectura de audio en FreeRTOS

```
 Core 1: rostro (50 FPS), motores, sensores, lógica del robot
 Core 0: WiFi + red/TTS + AUDIO

   lógica / IA ──audio::play("/hola.wav")──▶ [cola de comandos]
                                                   │
   tarea red (core 0) ──PCM del TTS──▶ [StreamBuffer en PSRAM]
                                                   │
                       ┌──────── tarea audio (core 0, prioridad alta) ────────┐
                       │ fuente (WAV / stream) → volumen + fundidos → I2S DMA │
                       │       └─ envolvente RMS → face::setMouthLevel()      │
                       └──────────────────────────────────────────────────────┘
```

**Reglas:**
- **Una sola tarea es dueña del I2S** (`audioTask`, fijada al **core 0**, prioridad ~5, pila de 6 KB). Nadie más llama a `i2s_channel_write`.
- El resto del robot solo envía **comandos** por una cola (`xQueueSend`): `PLAY_FILE`, `PLAY_STREAM`, `STOP`, `SET_VOLUME`. Así nunca se bloquea: si la cola está llena, la llamada vuelve al momento.
- `i2s_channel_write` bloquea **solo a la tarea de audio** mientras espera hueco en el DMA. Eso es lo correcto: es su forma de ir al ritmo exacto del reloj de audio sin gastar CPU.
- Con 6 × 240 muestras de DMA hay 90 ms de margen. Si WiFi acapara el core 0 un momento, el sonido no se corta.
- La boca del rostro se sincroniza sola: cada bloque de 256 muestras se calcula su RMS y se llama a `face::setMouthLevel(rms)` (seguro entre tareas). Al terminar, `face::setMouthLevel(-1)`.

Esquema de la tarea:

```cpp
void audioTask(void*) {
    int16_t buf[256];
    for (;;) {
        AudioCmd cmd;
        if (xQueueReceive(cmdQueue, &cmd, 0) == pdPASS) handle(cmd);   // no espera
        size_t n = source ? source->read(buf, 256) : 0;                  // WAV, stream o nada
        if (n == 0) { source = nullptr; vTaskDelay(pdMS_TO_TICKS(10)); continue; } // auto_clear = silencio
        applyVolumeAndFades(buf, n);
        face::setMouthLevel(rms(buf, n));
        i2s_channel_write(tx, buf, n * 2, &written, pdMS_TO_TICKS(100));
    }
}
```

Las fuentes comparten una interfaz mínima, de modo que añadir MP3, microSD o música no cambia la tarea:

```cpp
struct AudioSource { virtual size_t read(int16_t* dst, size_t maxSamples) = 0; virtual ~AudioSource() {} };
```

### 4.1 WAV / PCM desde la Flash (LittleFS)

- La tabla `default_16MB.csv` ya incluye una partición de datos de **3.4 MB**. Con `board_build.filesystem = littlefs`, los archivos de `data/` se suben con `pio run -t uploadfs`.
- 3.4 MB a 16 kHz mono 16 bit ≈ **1 min 50 s** de audio: suficiente para efectos y frases fijas ("¡Hola!", "No te he entendido"). Para cuentos y música hará falta una partición más grande (hasta ~9 MB con `app3M_fat9M_16MB.csv`), una microSD o un formato comprimido (MP3/ADPCM).
- `WavFileSource`:
  1. Abre el archivo y lee la cabecera RIFF/WAVE.
  2. Comprueba el bloque `fmt `: `audioFormat == 1` (PCM), `bitsPerSample == 16`, `channels == 1`. Si no cumple, lo rechaza con un error claro.
  3. Busca el bloque `data` (puede haber otros, como `LIST`, antes) y lee desde ahí bloques de 512 bytes.
  4. Si la frecuencia del WAV no es 16 kHz: fundido a silencio → `i2s_channel_disable` → `i2s_channel_reconfig_std_clock` → `i2s_channel_enable`. Mejor aún: convertir todos los archivos a **16 kHz mono 16 bit** antes de subirlos y no cambiar nunca el reloj (`ffmpeg -i in.mp3 -ar 16000 -ac 1 -c:a pcm_s16le out.wav`).

### 4.2 Stream de red (TTS)

- Pide al servicio TTS **PCM crudo 16 kHz mono 16 bit** (normalmente llamado `pcm_16000`, `LINEAR16` o similar). Así no hay que decodificar nada. Si solo da MP3, hará falta un decodificador (p. ej. libhelix).
- Una **tarea de red** (core 0, prioridad menor que audio) descarga los bloques HTTP/WebSocket y los mete en un `StreamBuffer` de ~64–128 KB **en PSRAM** (2–4 s de audio; aquí la PSRAM de 8 MB es ideal).
- `StreamSource` no empieza a sonar hasta tener un **pre-buffer de ~300 ms**. Así absorbe la irregularidad de la red.
- Si el buffer se vacía antes de que acabe la respuesta (*underrun*): fundido corto a silencio, y espera a recuperar el pre-buffer. Nunca se envía basura al amplificador.
- Ciclo con el rostro: `THINKING` mientras se espera la primera respuesta → `SPEAKING` al empezar a sonar → `IDLE`/`HAPPY` al vaciarse el stream.

## 5. Evitar "pops" y ruidos

1. **El reloj I2S nunca se para.** El canal se habilita una vez al arrancar y queda activo; `auto_clear = true` envía ceros cuando no hay audio. Sin BCLK, el MAX98357A entra en reposo, y al despertar hace "pop".
2. **Precarga de silencio** (`i2s_channel_preload_data`) antes de `i2s_channel_enable`: lo primero que recibe el amplificador son ceros.
3. **Fundidos de 10–20 ms** al empezar, al parar (`STOP`) y en los underruns. Cortar una onda a media amplitud produce un chasquido.
4. **Sin componente continua:** el audio debe estar centrado en 0. Un WAV de 8 bit sin signo mal convertido suena con golpe.
5. **Margen digital:** −3 a −6 dBFS como máximo. Al aplicar el volumen, satura (`clamp`) en lugar de dejar desbordar el `int16_t`.
6. **Alimentación:** el condensador de 100–470 µF en VIN, cables cortos y masa común evitan siseos y caídas de tensión en los graves.
7. **Pop al encender o al reiniciar:** con SD flotante el amplificador está activo durante el arranque, mientras los GPIO están indefinidos. La solución definitiva (requiere un cambio de cableado que tú decides) es llevar **SD a un GPIO libre con una resistencia de 100 kΩ a GND**. Así el amplificador arranca apagado, y el firmware lo enciende después de iniciar el I2S y lo apaga antes de un reinicio o del modo SLEEPING.

## 6. Habla con frases pregrabadas (sin internet)

Mientras no haya TTS en la nube, las frases se generan **en el PC** con una voz de Windows (Microsoft Helena, es-ES) y se incrustan en el firmware.

```powershell
powershell -ExecutionPolicy Bypass -File tools\generar_voz.ps1 -Nombre HOLA -Texto "¡Hola! Soy Jivo. ¿Cómo estás hoy?"
```

Genera `tools/out/HOLA.wav` (para escucharlo en el PC) y `clips/clip_hola.cpp` (el audio, que `tools/empaquetar_clips.py` lleva a la partición "clips" de la Flash; 16 kHz / 16 bit / mono, con los silencios recortados y el volumen normalizado). Opciones: `-Velocidad` (−10..10, por defecto −1), `-Tono` (por defecto `+10%`).
Para una frase nueva: ejecuta el script con otro `-Nombre`, añade `extern const audio::Clip CLIP_<NOMBRE>;` en `include/voice_clips.h` y llama a `audio::playClip(CLIP_<NOMBRE>)`. Cada segundo de voz ocupa 32 KB de Flash.

**Sincronía labios-voz** (`src/audio.cpp`): por cada bloque de 16 ms se calcula el nivel RMS de la voz original (sin aplicar volumen) y se convierte en apertura de boca: −42 dBFS = cerrada, −14 dBFS = abierta. Ese nivel se publica con **80 ms de retraso**, lo que tarda el bloque en atravesar el buffer DMA, para que la boca se mueva justo cuando suena la sílaba, y no antes.

**Coreografía** (`src/main.cpp`, tecla `v`, y automática al arrancar con `GREETING_ON_BOOT=1`):
HAPPY 0.6 s → SPEAKING mientras suena la voz → LISTENING 4 s (la frase termina en pregunta) → IDLE.

## 7. Altavoz 8 Ω / 1 W: corrección de graves

El diagnóstico (tecla `w`) dio que **solo los graves (150 y 300 Hz) suenan mal, incluso a volumen bajo**. Amplificador y alimentación están bien; es el altavoz, que no puede reproducir esas frecuencias y vibra.

- **Firmware:** `src/audio.cpp` aplica un paso alto Butterworth de 4º orden a `AUDIO_HPF_HZ` (350 Hz por defecto, en `include/config.h`) a la voz y a cualquier fuente futura (TTS, música). Los tonos de diagnóstico **no** se filtran, para poder seguir midiendo el altavoz. Con el clip actual, el pico queda en −3.4 dBFS (sin saturar) y el filtro quita solo 1.9 dB de energía, casi toda inaudible en este altavoz.
- Si aún suena algo de "chicharreo", sube a `-DAUDIO_HPF_HZ=450`. Si suena demasiado fino, bájalo a 250.
- **Mecánico (lo que más mejora el sonido):**
  1. Monta el altavoz en una **caja cerrada** (aunque sea pequeña, 100–200 cm³), o pegado a una pared interior del robot con una rejilla delante.
  2. Sella el borde con una junta o silicona: el aire de atrás no debe salir por delante.
  3. Fíjalo bien. Un altavoz suelto o con cables tocando la membrana zumba.
  4. Un poco de espuma o algodón dentro de la caja quita resonancias "de lata".
