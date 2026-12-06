#pragma once
// =============================================================================
//  config.h - Parametros ajustables del panel y del motor grafico.
//  Todos se pueden sobrescribir desde platformio.ini con -DNOMBRE=valor.
// =============================================================================

// ---- Panel ST7789 135x240 ----------------------------------------------------
// CONFIRMADO en hardware (2026-11-28): la prueba de colores y geometria se ve
// correcta con estos valores (inversion=1, RGB, offset 52/40, rotacion 1).
// El ST7789 tiene memoria interna de 240x320; los modulos de 1.14" de 135x240
// usan una ventana desplazada (offset) dentro de esa memoria.
#ifndef TFT_PANEL_WIDTH
#define TFT_PANEL_WIDTH   135
#endif
#ifndef TFT_PANEL_HEIGHT
#define TFT_PANEL_HEIGHT  240
#endif
#ifndef TFT_OFFSET_X
#define TFT_OFFSET_X       52   // (240 - 135) / 2 = 52.5  -> 52 (o 53 en algunos lotes)
#endif
#ifndef TFT_OFFSET_Y
#define TFT_OFFSET_Y       40   // (320 - 240) / 2 = 40
#endif
#ifndef TFT_INVERT
#define TFT_INVERT          1   // los paneles IPS ST7789 suelen requerir inversion
#endif
#ifndef TFT_RGB_ORDER
#define TFT_RGB_ORDER       0   // 0 = RGB, 1 = BGR (cambiar si rojo y azul salen cambiados)
#endif
#ifndef TFT_ROTATION
#define TFT_ROTATION        1   // 1 = horizontal 240x135 (conector a la izquierda). 3 = horizontal girado 180
#endif
#ifndef TFT_SPI_FREQ
#define TFT_SPI_FREQ  40000000  // 40 MHz seguro. Probar 80000000 si el cableado es corto.
#endif

// ---- Motor de animacion -----------------------------------------------------
#ifndef FACE_FPS
#define FACE_FPS               50
#endif
#ifndef FACE_TASK_CORE
#define FACE_TASK_CORE          1   // core 0 queda libre para WiFi / audio / IA
#endif
#ifndef FACE_TASK_PRIORITY
#define FACE_TASK_PRIORITY      2
#endif
#ifndef FACE_TASK_STACK
#define FACE_TASK_STACK      8192
#endif

// ---- Audio (MAX98357A por I2S) ----------------------------------------------
#ifndef AUDIO_SAMPLE_RATE
#define AUDIO_SAMPLE_RATE   16000   // Hz, 16 bit, mono (estandar de voz / TTS)
#endif
#ifndef AUDIO_VOLUME_DB
#define AUDIO_VOLUME_DB      -3.0f  // dBFS. 0 = maximo. Los clips ya vienen filtrados y limitados
#endif
#ifndef AUDIO_TASK_CORE
#define AUDIO_TASK_CORE         0   // core 0 (junto a WiFi), el rostro va en el 1
#endif
#ifndef AUDIO_TASK_PRIORITY
#define AUDIO_TASK_PRIORITY     5
#endif
#ifndef AUDIO_HPF_HZ
#define AUDIO_HPF_HZ          350   // paso alto (24 dB/oct) para el altavoz 8 ohm / 1 W:
                                    // quita los graves que no puede reproducir y le hacen
                                    // vibrar/sonar feo (diagnostico 'w': 150-300 Hz mal). 0 = sin filtro
#endif
// ---- Microfono (MAX9814 por ADC) --------------------------------------------
#ifndef MIC_SAMPLE_RATE
#define MIC_SAMPLE_RATE     16000   // Hz (mismo formato que el audio de salida / STT futuro)
#endif
#ifndef MIC_DIGITAL_GAIN
#define MIC_DIGITAL_GAIN       16   // cuentas ADC de 12 bit -> PCM 16 bit
#endif
#ifndef MIC_VAD_START_DB
#define MIC_VAD_START_DB     10.0f  // dB sobre el ruido de fondo para detectar voz
#endif
#ifndef MIC_VAD_STOP_DB
#define MIC_VAD_STOP_DB       6.0f  // dB sobre el ruido para considerar que sigue hablando
#endif
#ifndef MIC_VAD_MIN_MOD_DB
#define MIC_VAD_MIN_MOD_DB    4.0f  // variacion minima del nivel para ser voz (medido: voz 5.7-7.4, ruido ~2.9)
#endif
#ifndef MIC_CLAP_JUMP_DB
#define MIC_CLAP_JUMP_DB     12.0f  // salto brusco de nivel (en 20 ms) para una palmada
#endif
#ifndef MIC_CLAP_MIN_DB
#define MIC_CLAP_MIN_DB      15.0f  // y al menos esto sobre el ruido de fondo
#endif
#ifndef MIC_MAX_UTTER_MS
#define MIC_MAX_UTTER_MS    15000   // frase mas larga aceptada (los ninos se explican despacio)
#endif
#ifndef MIC_VAD_HANG_MS
#define MIC_VAD_HANG_MS       700   // silencio necesario para dar la frase por terminada
#endif
#ifndef MIC_RECORD_SECONDS
#define MIC_RECORD_SECONDS     20   // grabacion en PSRAM (frase maxima + margen)
#endif
#ifndef MIC_BARGE_VOICE
#define MIC_BARGE_VOICE         0   // 1 = interrumpir a Jivo hablandole encima. MEDIDO (2026-12-06):
                                    // con el MAX9814 (AGC) junto al altavoz, la voz del nino no se
                                    // distingue del eco por nivel (se cortaba solo). Requiere un
                                    // microfono lineal (I2S) y cancelacion de eco.
#endif
#ifndef MIC_BARGE_DB
#define MIC_BARGE_DB         12.0f  // interrumpir a Jivo: dB por encima de su propio eco en el microfono
#endif
#ifndef MIC_BARGE_MS
#define MIC_BARGE_MS          300   // ... sostenido este tiempo (una palmada o un golpe no bastan)
#endif
#ifndef MIC_TASK_PRIORITY
#define MIC_TASK_PRIORITY       4
#endif
#ifndef SLEEP_AFTER_MS
#define SLEEP_AFTER_MS      90000   // sin voz durante este tiempo -> SLEEPING
#endif

// ---- Internet e IA (servidor de JIVO -> OpenAI Realtime) --------------------
// El modelo, la voz y la personalidad se configuran en el servidor (servidor/.env).
#ifndef JIVO_TZ
#define JIVO_TZ          "<-05>5"   // zona horaria POSIX: UTC-5 sin horario de verano (la del PC)
#endif
#ifndef AI_FOLLOWUP_MS
#define AI_FOLLOWUP_MS        7000  // tras responder, escucha sin necesidad de decir "Jivo"
#endif
#ifndef AI_HISTORY_TURNS
#define AI_HISTORY_TURNS         6  // turnos de conversacion que recuerda
#endif
#ifndef AI_HISTORY_RESET_MS
#define AI_HISTORY_RESET_MS 180000  // la sesion (y lo hablado) sigue abierta 3 min sin hablar
#endif
#ifndef KWS_SENSITIVITY
#define KWS_SENSITIVITY       1.0f  // palabra "Jivo": >1 acepta mas (mas falsos), <1 mas estricto
#endif

#ifndef GREETING_ON_BOOT
#define GREETING_ON_BOOT        0   // 1 = decir "Hola, soy Jivo..." al terminar la prueba de pantalla
                                    // (0: ahora espera a que le digas "hola"; tecla v para el saludo)
#endif
#ifndef AUDIO_BOOT_BEEP
#define AUDIO_BOOT_BEEP         1   // 1 = pitido de prueba al arrancar
#endif

// ---- Demostracion -----------------------------------------------------------
#ifndef DEMO_AUTO_START
#define DEMO_AUTO_START         0   // 1 = recorrer todas las expresiones al arrancar
                                    // (0 desde que el robot conversa con el microfono)
#endif
#ifndef DEMO_STEP_MS
#define DEMO_STEP_MS         6000   // tiempo que se muestra cada expresion
#endif
#ifndef RUN_DISPLAY_TEST_ON_BOOT
#define RUN_DISPLAY_TEST_ON_BOOT 1  // 1 = prueba de colores al arrancar
#endif
