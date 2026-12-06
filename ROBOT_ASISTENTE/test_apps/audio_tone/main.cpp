// =============================================================================
//  TEST MINIMO DE AUDIO - MAX98357A por I2S (ESP32-S3)
//
//  Genera un tono senoidal de 440 Hz durante 2 s, luego 3 s de silencio, y
//  repite. Sirve para confirmar cableado, amplificador y altavoz.
//
//  Driver: ESP-IDF 5.x "I2S estandar" (driver/i2s_std.h).
//          NO usa el driver antiguo driver/i2s.h (obsoleto).
//
//  Formato de audio:
//    - Frecuencia de muestreo : 16000 Hz  (la que usara la voz / TTS del robot)
//    - Resolucion             : 16 bit con signo (PCM little-endian)
//    - Canales                : MONO (el hardware lo duplica en L y R)
//    - Formato del bus        : I2S Philips estandar (el que espera el MAX98357A)
//
//  Comandos por el Monitor Serie (115200):
//    p = reproducir el tono ya     s = parar/reanudar la repeticion automatica
//    + / - = subir / bajar volumen (pasos de 3 dB)
// =============================================================================

#include <Arduino.h>
#include <math.h>
#include <driver/i2s_std.h>
#include <esp_err.h>

#include "pins.h"

// ---- Parametros del test -----------------------------------------------------
constexpr uint32_t SAMPLE_RATE   = 16000;   // Hz
constexpr float    TONE_HZ       = 440.0f;  // La4
constexpr uint32_t TONE_MS       = 2000;    // duracion del tono
constexpr uint32_t PAUSE_MS      = 3000;    // silencio entre repeticiones
constexpr uint32_t FADE_MS       = 20;      // rampa de entrada/salida (anti "click")
constexpr size_t   CHUNK_SAMPLES = 256;     // muestras por escritura (16 ms)

// Amplitud inicial: -6 dBFS (50 %). Con GAIN flotante (9 dB) y 5 V el
// MAX98357A satura antes que la senal digital; 0 dBFS suena distorsionado
// en altavoces pequenos. Ajustable en vivo con + / -.
float amplitudeDb = -6.0f;

i2s_chan_handle_t txChan = nullptr;
bool  autoRepeat  = true;

// -----------------------------------------------------------------------------
// Comprobacion de errores: informa del paso que fallo y su causa.
// -----------------------------------------------------------------------------
static bool check(esp_err_t err, const char* step) {
    if (err == ESP_OK) return true;
    Serial.printf("[I2S] ERROR en %s: %s (0x%x)\n", step, esp_err_to_name(err), err);
    return false;
}

// -----------------------------------------------------------------------------
// Inicializa el canal I2S TX. Devuelve false (y libera recursos) si algo falla.
// -----------------------------------------------------------------------------
static bool i2sInit() {
    // 1) Canal TX en modo maestro (el ESP32 genera BCLK y WS)
    i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chanCfg.dma_desc_num  = 6;      // 6 buffers DMA ...
    chanCfg.dma_frame_num = 240;    // ... de 240 muestras = 90 ms de margen a 16 kHz
    chanCfg.auto_clear    = true;   // si no llegan datos, el DMA envia CEROS (silencio,
                                    // no repite el ultimo buffer -> sin zumbidos)
    if (!check(i2s_new_channel(&chanCfg, &txChan, nullptr), "i2s_new_channel")) return false;

    // 2) Modo estandar Philips, 16 bit, mono
    i2s_std_config_t stdCfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,                 // el MAX98357A no necesita MCLK
            .bclk = (gpio_num_t)PIN_I2S_BCLK,
            .ws   = (gpio_num_t)PIN_I2S_WS,
            .dout = (gpio_num_t)PIN_I2S_DOUT,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    // Mono duplicado en ambos slots: suena igual tanto si el SD flotante
    // selecciona el canal izquierdo, el derecho o la mezcla (L+R)/2.
    stdCfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;

    if (!check(i2s_channel_init_std_mode(txChan, &stdCfg), "i2s_channel_init_std_mode")) {
        i2s_del_channel(txChan);
        txChan = nullptr;
        return false;
    }

    // 3) Precargar silencio en el DMA antes de arrancar el reloj: el primer
    //    sonido que recibe el amplificador es "cero", no basura de memoria.
    static int16_t zeros[CHUNK_SAMPLES] = {0};
    size_t loaded = 0;
    for (int i = 0; i < 8; ++i) {
        if (i2s_channel_preload_data(txChan, zeros, sizeof(zeros), &loaded) != ESP_OK || loaded == 0) break;
    }

    // 4) Arrancar. El reloj I2S queda SIEMPRE en marcha: parar y arrancar
    //    BCLK hace que el MAX98357A entre/salga de reposo y produzca un "pop".
    if (!check(i2s_channel_enable(txChan), "i2s_channel_enable")) {
        i2s_del_channel(txChan);
        txChan = nullptr;
        return false;
    }
    return true;
}

// -----------------------------------------------------------------------------
// Envia muestras al I2S. Bloquea solo hasta que haya hueco en el DMA.
// -----------------------------------------------------------------------------
static bool i2sWrite(const int16_t* data, size_t samples) {
    size_t written = 0;
    esp_err_t err = i2s_channel_write(txChan, data, samples * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
    if (err != ESP_OK || written != samples * sizeof(int16_t)) {
        Serial.printf("[I2S] escritura incompleta: %s (%u/%u bytes)\n", esp_err_to_name(err),
                      (unsigned)written, (unsigned)(samples * sizeof(int16_t)));
        return false;
    }
    return true;
}

// -----------------------------------------------------------------------------
// Tono senoidal con rampas de entrada y salida (coseno alzado).
// La fase se acumula de forma continua -> sin discontinuidades entre bloques.
// -----------------------------------------------------------------------------
static void playTone(float freq, uint32_t durationMs) {
    const uint32_t total = SAMPLE_RATE * durationMs / 1000;
    const uint32_t fade  = SAMPLE_RATE * FADE_MS / 1000;
    const float    amp   = 32767.0f * powf(10.0f, amplitudeDb / 20.0f);
    const float    step  = 2.0f * (float)M_PI * freq / SAMPLE_RATE;

    int16_t buf[CHUNK_SAMPLES];
    float   phase = 0.0f;
    uint32_t n = 0;

    Serial.printf("[TONO] %.0f Hz, %lu ms, %.1f dBFS, %lu Hz / 16 bit / mono\n", freq,
                  (unsigned long)durationMs, amplitudeDb, (unsigned long)SAMPLE_RATE);
    const uint32_t t0 = millis();

    while (n < total) {
        const size_t count = (total - n) < CHUNK_SAMPLES ? (total - n) : CHUNK_SAMPLES;
        for (size_t i = 0; i < count; ++i, ++n) {
            float env = 1.0f;
            if (n < fade)              env = 0.5f - 0.5f * cosf((float)M_PI * n / fade);
            else if (n >= total - fade) env = 0.5f - 0.5f * cosf((float)M_PI * (total - n) / fade);
            buf[i] = (int16_t)lroundf(amp * env * sinf(phase));
            phase += step;
            if (phase >= 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
        }
        if (!i2sWrite(buf, count)) return;
    }
    Serial.printf("[TONO] fin (%lu ms enviados al DMA)\n", (unsigned long)(millis() - t0));
    // Al terminar no hace falta escribir nada: auto_clear envia silencio.
}

// =============================================================================
uint32_t nextToneMs = 0;
bool     audioOk    = false;

void setup() {
    Serial.begin(115200);
    Serial.println(F("\n*** TEST AUDIO MAX98357A (I2S estandar, ESP-IDF 5) ***"));
    Serial.printf("BCLK=GPIO%d  WS=GPIO%d  DIN=GPIO%d\n", PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT);

    audioOk = i2sInit();
    if (!audioOk) {
        Serial.println(F("[I2S] No se pudo iniciar el audio. Revisa los pines o si otro codigo usa I2S_NUM_0."));
        return;
    }
    Serial.println(F("[I2S] OK. Comandos: p = tono, s = repeticion on/off, +/- = volumen"));
    nextToneMs = millis() + 500;   // pequena pausa: el amplificador se estabiliza
}

void loop() {
    if (!audioOk) { vTaskDelay(pdMS_TO_TICKS(1000)); return; }

    while (Serial.available()) {
        switch (Serial.read()) {
            case 'p': case 'P': nextToneMs = millis(); break;
            case 's': case 'S':
                autoRepeat = !autoRepeat;
                Serial.printf("[TEST] repeticion %s\n", autoRepeat ? "activada" : "detenida");
                break;
            case '+': amplitudeDb = fminf(0.0f,   amplitudeDb + 3.0f); Serial.printf("[VOL] %.0f dBFS\n", amplitudeDb); break;
            case '-': amplitudeDb = fmaxf(-30.0f, amplitudeDb - 3.0f); Serial.printf("[VOL] %.0f dBFS\n", amplitudeDb); break;
            default: break;
        }
    }

    if (nextToneMs && (int32_t)(millis() - nextToneMs) >= 0) {
        playTone(TONE_HZ, TONE_MS);
        nextToneMs = autoRepeat ? millis() + PAUSE_MS : 0;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
}
