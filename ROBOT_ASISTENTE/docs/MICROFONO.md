# Micrófono MAX9814 — conversación con Jivo

## 1. Conexión

| MAX9814 | ESP32-S3 | Nota |
|---|---|---|
| **VDD** | **3V3** | No a 5 V: la salida podría superar el rango del ADC |
| **GND** | **GND** | Masa común con el resto |
| **OUT** | **GPIO 4** | ADC1 canal 3 (el ADC2 no funciona con WiFi) |
| **GAIN** | sin conectar | 60 dB, para hablar a 30–80 cm. A GND = 50 dB, a VDD = 40 dB |
| **A/R** | sin conectar | Ajuste de fábrica del control automático de ganancia (AGC) |

GPIO 4 no choca con la pantalla (8–12), el I2S (16–18) ni la PSRAM (35–37).

**Montaje:** pon el micrófono **lejos del altavoz**, en el otro extremo del robot si puedes, apuntando hacia donde estará el niño. Cables cortos, o trenzados con GND.

## 2. Comprobar que funciona

Al arrancar, y cada 2 s, el firmware mide la tensión de reposo de OUT:

| Mensaje | Significado |
|---|---|
| `[MIC] OK: microfono detectado (reposo 1.2x V)` | Conectado y alimentado correctamente |
| `[MIC] AVISO: reposo 0.0x V ... no conectado` | OUT no llega a GPIO 4, o falta VDD/GND |
| `[MIC] AVISO: reposo 2.x V ... revisa que VDD sea 3V3` | Alimentado a 5 V o mal cableado |

Mientras no esté bien conectado, el robot **no** reacciona a sonidos (sin falsas detecciones). Se puede conectar con el robot encendido: lo detecta solo.

### Medidor (tecla `m`)

```
[MIC]  -48.2 dBFS | ruido  -50.1 | reposo 1.24 V | ........................
[MIC]  -27.5 dBFS | ruido  -50.1 | reposo 1.24 V | #############........... VOZ
```

En silencio, el nivel debe quedarse cerca del "ruido". Al hablar debe subir **10 dB o más** y aparecer `VOZ`.

### Calidad (tecla `r`)

Repite por el altavoz tu última frase. Si se oye clara, el micrófono está listo para el reconocimiento de voz de la fase de IA.

## 3. Cómo reacciona Jivo

| Lo que haces | Lo que hace Jivo |
|---|---|
| Le hablas | **LISTENING**: las barras bajo los ojos siguen tu voz |
| Te callas (0.7 s) | **THINKING** durante ~1 s, luego responde (HAPPY → SPEAKING) |
| Respondes al saludo | "¡Qué bien! Me alegra mucho escucharte." |
| Le sigues hablando | Una de: "¡Qué interesante! Cuéntame más.", "¡Me encanta hablar contigo!", "¡Ja, ja! ¡Qué divertido!", "Mmm... ¡Qué buena idea!" |
| Palmada | **SURPRISED** y luego te escucha |
| 90 s sin hablarle | **SLEEPING** |
| Le hablas dormido | Se despierta: "¡Uy! Me quedé dormido. ¡Hola otra vez!" |

Mientras Jivo habla, el micrófono se "tapa", y sigue así 350 ms después, para que no se oiga a sí mismo.

## 4. Ajustes (`include/config.h`)

| Parámetro | Por defecto | Si… |
|---|---|---|
| `MIC_VAD_START_DB` | 9 dB | Reacciona a ruidos → súbelo a 12. No te detecta → bájalo a 6 |
| `MIC_VAD_HANG_MS` | 700 ms | Te corta a mitad de frase → 1000 |
| `SLEEP_AFTER_MS` | 90000 | Tiempo hasta dormirse |
| `MIC_DIGITAL_GAIN` | 16 | La repetición (`r`) se oye floja o saturada |

## 5. Arquitectura

```
 MAX9814 ─OUT─▶ GPIO4 ─ADC continuo + DMA, 16 kHz─▶ tarea "mic" (core 0)
                                   │  quita el nivel de reposo, PCM 16 bit
                                   ├─▶ anillo de 8 s en PSRAM (última frase + 300 ms previos)
                                   └─▶ detector de voz (bloques de 20 ms, ruido adaptativo)
                                            │ SPEECH_START / SPEECH_END / CLAP
                                            ▼
                              conversation (loop) ─▶ rostro + audio
```

**Fase de IA:** en el estado THINKING, `mic::lastUtterance()` ya da la frase grabada en 16 kHz / 16 bit / mono, el formato que piden los servicios de voz a texto. Solo hay que enviarla, recibir la respuesta y reproducirla con la boca sincronizada (ya implementado).
