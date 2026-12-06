#include "audio.h"

#include <atomic>
#include <math.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>

#include "config.h"
#include "face.h"
#include "pins.h"

namespace {

constexpr size_t   CHUNK   = 256;   // muestras por escritura (16 ms a 16 kHz)
constexpr uint32_t FADE_MS = 20;

enum CmdType : uint8_t { CMD_TONE, CMD_CLIP, CMD_MELODY, CMD_STREAM };

// Buffer circular de la voz en streaming (PSRAM)
constexpr size_t STREAM_CAP = 16000 * 20;
int16_t*              streamBuf = nullptr;
std::atomic<uint32_t> streamHead{0}, streamTail{0};   // contadores monotonos (escribe / lee)
std::atomic<bool>     streamEnded{true};
struct Cmd {
    CmdType            type;
    float              freq;
    uint32_t           ms;        // CMD_MELODY: numero de notas
    const audio::Clip* clip;
    float              levelDb;   // NAN = usar el volumen general
    const audio::Note* notes;
};

// --- Sincronia labios-voz ----------------------------------------------------
// Un bloque escrito ahora suena cuando el DMA ha vaciado lo que tenia delante
// (~6 x 240 muestras = 90 ms). Por eso el nivel de boca se publica con un
// retraso de LIP_DELAY bloques (5 x 16 ms = 80 ms): boca y sonido coinciden.
constexpr int   LIP_DELAY = 5;
// Nivel de voz -> apertura de boca: -40 dBFS = cerrada, -10 dBFS = abierta
// (clips comprimidos por tools/generar_voz.ps1: la voz va de -25 a -10 dBFS).
constexpr float LIP_DB_CLOSED = -40.f;
constexpr float LIP_DB_OPEN   = -10.f;

// --- Correccion del altavoz -----------------------------------------------------
// Paso alto Butterworth de 4o orden (2 biquads en cascada) a AUDIO_HPF_HZ.
// El altavoz pequeno no reproduce esos graves: solo lo hacen vibrar y suenan
// rasposos. Se aplica a la voz y a cualquier fuente futura (TTS, musica);
// los tonos de diagnostico NO se filtran para poder medir el altavoz.
class SpeakerHpf {
public:
    SpeakerHpf() {
        enabled_ = AUDIO_HPF_HZ > 0;
        if (!enabled_) return;
        // Q de las dos secciones de un Butterworth de 4o orden
        const float qs[2] = {0.5412f, 1.3066f};
        for (int s = 0; s < 2; ++s) {
            const float w  = 2.f * (float)M_PI * AUDIO_HPF_HZ / AUDIO_SAMPLE_RATE;
            const float c  = cosf(w), al = sinf(w) / (2.f * qs[s]), a0 = 1.f + al;
            b0_[s] = (1.f + c) * 0.5f / a0;
            b1_[s] = -(1.f + c) / a0;
            b2_[s] = b0_[s];
            a1_[s] = -2.f * c / a0;
            a2_[s] = (1.f - al) / a0;
        }
        reset();
    }
    void reset() { for (int s = 0; s < 2; ++s) x1_[s] = x2_[s] = y1_[s] = y2_[s] = 0.f; }
    float process(float v) {
        if (!enabled_) return v;
        for (int s = 0; s < 2; ++s) {
            const float y = b0_[s] * v + b1_[s] * x1_[s] + b2_[s] * x2_[s] - a1_[s] * y1_[s] - a2_[s] * y2_[s];
            x2_[s] = x1_[s]; x1_[s] = v; y2_[s] = y1_[s]; y1_[s] = y;
            v = y;
        }
        return v;
    }
private:
    bool  enabled_ = false;
    float b0_[2], b1_[2], b2_[2], a1_[2], a2_[2];
    float x1_[2], x2_[2], y1_[2], y2_[2];
};
SpeakerHpf speakerHpf;

float lipLevel(const int16_t* s, size_t n) {
    if (n == 0) return 0.f;
    float acc = 0.f;
    for (size_t i = 0; i < n; ++i) acc += (float)s[i] * (float)s[i];
    const float rms = sqrtf(acc / n);
    if (rms < 1.f) return 0.f;
    const float db = 20.f * log10f(rms / 32768.f);
    const float v  = (db - LIP_DB_CLOSED) / (LIP_DB_OPEN - LIP_DB_CLOSED);
    return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}

i2s_chan_handle_t  tx    = nullptr;
QueueHandle_t      queue = nullptr;
std::atomic<bool>  playing{false};
std::atomic<bool>  stopReq{false};
std::atomic<float> volDb{AUDIO_VOLUME_DB};
std::atomic<float> outDb{-90.f};          // nivel de lo ultimo enviado al altavoz (eco esperado)
std::atomic<uint32_t> streamOrigin{0};   // streamTail al empezar la respuesta (para streamPlayedMs)

// Escribe al I2S y anota el nivel enviado: el microfono lo usa para separar
// su propio eco de la voz de un nino que interrumpe.
esp_err_t writeOut(const int16_t* b, size_t bytes, size_t* written, TickType_t wait) {
    double acc = 0;
    const size_t n = bytes / 2;
    for (size_t i = 0; i < n; ++i) acc += (double)b[i] * b[i];
    const float rms = n ? sqrtf((float)(acc / n)) : 0.f;
    outDb = rms > 1.f ? 20.f * log10f(rms / 32768.f) : -90.f;
    return i2s_channel_write(tx, b, bytes, written, wait);
}

bool check(esp_err_t err, const char* step) {
    if (err == ESP_OK) return true;
    Serial.printf("[AUDIO] ERROR en %s: %s (0x%x)\n", step, esp_err_to_name(err), err);
    return false;
}

bool initI2S() {
    i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chanCfg.dma_desc_num  = 6;
    chanCfg.dma_frame_num = 240;    // 6 x 240 = 90 ms de margen
    chanCfg.auto_clear    = true;   // sin datos -> el DMA envia silencio
    if (!check(i2s_new_channel(&chanCfg, &tx, nullptr), "i2s_new_channel")) return false;

    i2s_std_config_t stdCfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = (gpio_num_t)PIN_I2S_BCLK,
            .ws   = (gpio_num_t)PIN_I2S_WS,
            .dout = (gpio_num_t)PIN_I2S_DOUT,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    stdCfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;   // mono duplicado en L y R

    if (!check(i2s_channel_init_std_mode(tx, &stdCfg), "i2s_channel_init_std_mode")) {
        i2s_del_channel(tx); tx = nullptr; return false;
    }
    static int16_t zeros[CHUNK] = {0};
    size_t loaded = 0;
    for (int i = 0; i < 8; ++i)
        if (i2s_channel_preload_data(tx, zeros, sizeof(zeros), &loaded) != ESP_OK || loaded == 0) break;

    if (!check(i2s_channel_enable(tx), "i2s_channel_enable")) {   // el reloj queda siempre activo
        i2s_del_channel(tx); tx = nullptr; return false;
    }
    return true;
}

void renderTone(float freq, uint32_t ms, float levelDb) {
    const uint32_t total = (uint32_t)AUDIO_SAMPLE_RATE * ms / 1000;
    const uint32_t fade  = AUDIO_SAMPLE_RATE * FADE_MS / 1000;
    const float    db    = isnan(levelDb) ? volDb.load() : levelDb;
    const float    amp   = freq > 0.f ? 32767.0f * powf(10.0f, db / 20.0f) : 0.f;   // freq 0 = silencio
    const float    step  = 2.0f * (float)M_PI * freq / AUDIO_SAMPLE_RATE;

    int16_t  buf[CHUNK];
    float    phase = 0.f;
    uint32_t n = 0, stopAt = UINT32_MAX;
    bool     done = false;

    while (!done) {
        if (stopReq.exchange(false) && stopAt == UINT32_MAX) stopAt = n;   // fundido de salida
        size_t count = 0;
        float  envSum = 0.f;
        for (; count < CHUNK; ++count, ++n) {
            if (n >= total || (stopAt != UINT32_MAX && n >= stopAt + fade)) { done = true; break; }
            float env = 1.f;
            if (n < fade)               env = 0.5f - 0.5f * cosf((float)M_PI * n / fade);
            else if (n >= total - fade) env = 0.5f - 0.5f * cosf((float)M_PI * (total - n) / fade);
            if (stopAt != UINT32_MAX)   env *= 1.f - (float)(n - stopAt) / fade;
            buf[count] = (int16_t)lroundf(amp * env * sinf(phase));
            envSum += env;
            phase += step;
            if (phase >= 2.f * (float)M_PI) phase -= 2.f * (float)M_PI;
        }
        if (count == 0) break;
        if (amp > 0.f) face::setMouthLevel(0.8f * envSum / count);   // la boca sigue al sonido
        size_t written = 0;
        esp_err_t err = writeOut(buf, count * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
        if (err != ESP_OK) { Serial.printf("[AUDIO] escritura: %s\n", esp_err_to_name(err)); break; }
    }
    face::setMouthLevel(-1.f);   // la boca vuelve a la animacion automatica
}

// Reproduce un clip PCM desde la Flash, con volumen, fundidos y boca sincronizada.
void renderClip(const audio::Clip& clip) {
    const uint32_t fade  = AUDIO_SAMPLE_RATE * FADE_MS / 1000;
    const uint32_t total = clip.count;
    const float    gain  = powf(10.0f, volDb.load() / 20.0f);

    int16_t  buf[CHUNK];
    float    lips[LIP_DELAY] = {0};   // linea de retardo de niveles de boca
    int      lipIdx = 0;
    uint32_t n = 0, stopAt = UINT32_MAX;
    bool     done = false;

    speakerHpf.reset();
    face::setMouthLevel(0.f);   // boca controlada por la voz desde ya (cerrada)
    while (!done) {
        if (stopReq.exchange(false) && stopAt == UINT32_MAX) stopAt = n;
        const uint32_t start = n;
        size_t count = 0;
        for (; count < CHUNK; ++count, ++n) {
            if (n >= total || (stopAt != UINT32_MAX && n >= stopAt + fade)) { done = true; break; }
            float env = gain;
            if (n < fade)               env *= (float)n / fade;               // anti "click"
            else if (n >= total - fade) env *= (float)(total - n) / fade;
            if (stopAt != UINT32_MAX)   env *= 1.f - (float)(n - stopAt) / fade;
            float v = speakerHpf.process((float)clip.samples[n]) * env;
            buf[count] = (int16_t)(v > 32767.f ? 32767 : (v < -32768.f ? -32768 : v));
        }
        if (count == 0) break;

        // Nivel del bloque (sobre la voz original: el volumen no cambia la boca)
        face::setMouthLevel(lips[lipIdx]);
        lips[lipIdx] = lipLevel(clip.samples + start, count);
        lipIdx = (lipIdx + 1) % LIP_DELAY;

        size_t written = 0;
        esp_err_t err = writeOut(buf, count * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
        if (err != ESP_OK) { Serial.printf("[AUDIO] escritura: %s\n", esp_err_to_name(err)); break; }
    }
    // Vaciar la linea de retardo al ritmo del audio que aun esta en el DMA.
    for (int i = 0; i < LIP_DELAY; ++i) {
        face::setMouthLevel(lips[lipIdx]);
        lipIdx = (lipIdx + 1) % LIP_DELAY;
        vTaskDelay(pdMS_TO_TICKS(CHUNK * 1000 / AUDIO_SAMPLE_RATE));
    }
    face::setMouthLevel(-1.f);   // libera la boca (animacion automatica)
}

// Voz en streaming: espera 250 ms de colchon, reproduce lo que va llegando y,
// si la red se retrasa, rellena con silencio sin cortar el reloj I2S.
void renderStream() {
    const float gain = powf(10.0f, volDb.load() / 20.0f);
    int16_t buf[CHUNK];
    float   lips[LIP_DELAY] = {0};
    int     lipIdx = 0;
    const uint32_t prebuffer = AUDIO_SAMPLE_RATE / 4;
    uint32_t t0 = millis();
    // Colchon inicial
    while (streamHead.load() - streamTail.load() < prebuffer && !streamEnded.load() && millis() - t0 < 3000) {
        if (stopReq.load()) break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    speakerHpf.reset();
    face::setMouthLevel(0.f);
    uint32_t starvedMs = 0;
    float fadeIn = 0.f;
    for (;;) {
        if (stopReq.exchange(false)) break;
        const uint32_t avail = streamHead.load() - streamTail.load();
        size_t n = avail < CHUNK ? avail : CHUNK;
        if (n == 0) {
            if (streamEnded.load()) break;
            if (++starvedMs > 400) { if (millis() - t0 > 60000) break; }   // la red no responde
            memset(buf, 0, sizeof(buf));
            size_t w; writeOut(buf, sizeof(buf), &w, pdMS_TO_TICKS(100));
            face::setMouthLevel(0.f);
            continue;
        }
        starvedMs = 0;
        const uint32_t tail = streamTail.load();
        int16_t raw[CHUNK];
        for (size_t i = 0; i < n; ++i) raw[i] = streamBuf[(tail + i) % STREAM_CAP];
        streamTail = tail + n;
        for (size_t i = 0; i < n; ++i) {
            fadeIn = fadeIn < 1.f ? fadeIn + 1.f / 320.f : 1.f;   // 20 ms de entrada suave
            float v = speakerHpf.process((float)raw[i]) * gain * fadeIn;
            buf[i] = (int16_t)(v > 32767.f ? 32767 : (v < -32768.f ? -32768 : v));
        }
        face::setMouthLevel(lips[lipIdx]);
        lips[lipIdx] = lipLevel(raw, n);
        lipIdx = (lipIdx + 1) % LIP_DELAY;
        size_t written = 0;
        if (writeOut(buf, n * sizeof(int16_t), &written, pdMS_TO_TICKS(200)) != ESP_OK) break;
    }
    for (int i = 0; i < LIP_DELAY; ++i) {
        face::setMouthLevel(lips[lipIdx]);
        lipIdx = (lipIdx + 1) % LIP_DELAY;
        vTaskDelay(pdMS_TO_TICKS(CHUNK * 1000 / AUDIO_SAMPLE_RATE));
    }
    face::setMouthLevel(-1.f);
    streamEnded = true;
}

// "Canta" una melodia: fundamental + armonicos suaves (timbre de flauta/caja de
// musica), envolvente ADSR por nota y boca sincronizada con retardo DMA.
void renderMelody(const audio::Note* notes, size_t count) {
    const float gain = 32767.0f * powf(10.0f, volDb.load() / 20.0f) * 0.62f;   // margen para armonicos
    int16_t buf[CHUNK];
    float   lips[LIP_DELAY] = {0};
    int     lipIdx = 0;
    bool    stopping = false;
    float   stopEnv  = 1.f;

    face::setMouthLevel(0.f);
    for (size_t k = 0; k < count && !(stopping && stopEnv <= 0.f); ++k) {
        const float    hz    = notes[k].hz;
        const uint32_t total = (uint32_t)AUDIO_SAMPLE_RATE * notes[k].ms / 1000;
        const uint32_t att = AUDIO_SAMPLE_RATE * 12 / 1000, rel = AUDIO_SAMPLE_RATE * 60 / 1000;
        const float    step = 2.f * (float)M_PI * hz / AUDIO_SAMPLE_RATE;
        float phase = 0.f;
        // Vibrato suave (5.5 Hz) en notas largas: suena mas "cantado"
        const float vibStep = 2.f * (float)M_PI * 5.5f / AUDIO_SAMPLE_RATE;
        float vib = 0.f;

        for (uint32_t n = 0; n < total && !(stopping && stopEnv <= 0.f);) {
            if (stopReq.exchange(false)) stopping = true;
            size_t count2 = 0; float envSum = 0.f;
            for (; count2 < CHUNK && n < total; ++count2, ++n) {
                float env;
                if (n < att)                env = (float)n / att;                          // ataque
                else if (n < att + 2400)    env = 1.f - 0.25f * (float)(n - att) / 2400;   // caida
                else                        env = 0.75f;                                   // sostenido
                if (n + rel > total)        env *= (float)(total - n) / rel;               // relajacion
                if (stopping)               { stopEnv -= 1.f / (AUDIO_SAMPLE_RATE * FADE_MS / 1000); env *= fmaxf(0.f, stopEnv); }
                float v = 0.f;
                if (hz > 0.f) {
                    const float vibK = n > AUDIO_SAMPLE_RATE / 4 ? 0.006f : 0.f;
                    phase += step * (1.f + vibK * sinf(vib)); vib += vibStep;
                    if (phase > 2.f * (float)M_PI) phase -= 2.f * (float)M_PI;
                    v = sinf(phase) + 0.30f * sinf(2.f * phase) + 0.12f * sinf(3.f * phase);
                } else {
                    env = 0.f;
                }
                v *= env * gain;
                buf[count2] = (int16_t)(v > 32767.f ? 32767 : (v < -32768.f ? -32768 : v));
                envSum += env;
            }
            if (count2 == 0) break;
            face::setMouthLevel(lips[lipIdx]);
            lips[lipIdx] = hz > 0.f ? fminf(1.f, 0.35f + 0.75f * envSum / count2) : 0.f;
            lipIdx = (lipIdx + 1) % LIP_DELAY;
            size_t written = 0;
            if (writeOut(buf, count2 * sizeof(int16_t), &written, pdMS_TO_TICKS(200)) != ESP_OK) {
                stopping = true; stopEnv = 0.f;   // error de I2S: salir ya
            }
        }
    }
    for (int i = 0; i < LIP_DELAY; ++i) {
        face::setMouthLevel(lips[lipIdx]);
        lipIdx = (lipIdx + 1) % LIP_DELAY;
        vTaskDelay(pdMS_TO_TICKS(CHUNK * 1000 / AUDIO_SAMPLE_RATE));
    }
    face::setMouthLevel(-1.f);
}

void audioTask(void*) {
    Cmd cmd;
    for (;;) {
        if (xQueueReceive(queue, &cmd, portMAX_DELAY) != pdPASS) continue;
        stopReq = false;
        playing = true;
        if (cmd.type == CMD_TONE) {
            if (cmd.freq > 0.f)
                Serial.printf("[AUDIO] tono %.0f Hz, %lu ms, %.0f dBFS\n", cmd.freq, (unsigned long)cmd.ms,
                              isnan(cmd.levelDb) ? volDb.load() : cmd.levelDb);
            renderTone(cmd.freq, cmd.ms, cmd.levelDb);
        } else if (cmd.type == CMD_CLIP && cmd.clip) {
            Serial.printf("[AUDIO] voz: \"%s\" (%lu ms, %.0f dBFS)\n", cmd.clip->text,
                          (unsigned long)(cmd.clip->count * 1000 / AUDIO_SAMPLE_RATE), volDb.load());
            renderClip(*cmd.clip);
        } else if (cmd.type == CMD_STREAM) {
            renderStream();
        } else if (cmd.type == CMD_MELODY && cmd.notes) {
            Serial.printf("[AUDIO] melodia de %lu notas\n", (unsigned long)cmd.ms);
            renderMelody(cmd.notes, cmd.ms);
        }
        playing = uxQueueMessagesWaiting(queue) > 0;
    }
}

}  // namespace

namespace audio {

bool begin() {
    if (queue) return true;
    if (!initI2S()) return false;
    queue = xQueueCreate(24, sizeof(Cmd));   // cabe la secuencia de diagnostico completa
    streamBuf = (int16_t*)heap_caps_malloc(STREAM_CAP * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!queue) { Serial.println(F("[AUDIO] ERROR: sin memoria para la cola")); return false; }
    if (xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, AUDIO_TASK_PRIORITY, nullptr,
                                AUDIO_TASK_CORE) != pdPASS) {
        Serial.println(F("[AUDIO] ERROR: no se pudo crear la tarea"));
        return false;
    }
    return true;
}

bool playTone(float freqHz, uint32_t durationMs, float levelDb) {
    if (!queue) return false;
    Cmd c{CMD_TONE, freqHz, durationMs, nullptr, levelDb, nullptr};
    if (xQueueSend(queue, &c, 0) != pdPASS) return false;   // nunca bloquea
    playing = true;
    return true;
}

bool playClip(const Clip& clip) {
    if (!queue || !clip.samples || clip.count == 0) return false;
    Cmd c{CMD_CLIP, 0.f, 0, &clip, NAN, nullptr};
    if (xQueueSend(queue, &c, 0) != pdPASS) return false;
    playing = true;
    return true;
}

bool streamBegin() {
    if (!queue || !streamBuf) return false;
    streamTail = streamHead.load();
    streamOrigin = streamTail.load();
    streamEnded = false;
    Cmd c{CMD_STREAM, 0.f, 0, nullptr, NAN, nullptr};
    if (xQueueSend(queue, &c, 0) != pdPASS) { streamEnded = true; return false; }
    playing = true;
    return true;
}

void streamWrite(const int16_t* pcm, size_t n) {
    if (!streamBuf) return;
    for (size_t i = 0; i < n; ++i) {
        while (streamHead.load() - streamTail.load() >= STREAM_CAP - 1) {   // lleno: esperar al altavoz
            if (streamEnded.load()) return;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        const uint32_t h = streamHead.load();
        streamBuf[h % STREAM_CAP] = pcm[i];
        streamHead = h + 1;
    }
}

void streamEnd()   { streamEnded = true; }
void streamAbort() { streamTail = streamHead.load(); streamEnded = true; stopReq = true; }

bool playMelody(const Note* notes, size_t count) {
    if (!queue || !notes || count == 0) return false;
    Cmd c{CMD_MELODY, 0.f, (uint32_t)count, nullptr, NAN, notes};
    if (xQueueSend(queue, &c, 0) != pdPASS) return false;
    playing = true;
    return true;
}

void stop() {
    if (!queue) return;
    xQueueReset(queue);
    stopReq = true;
}

bool  isPlaying()           { return playing.load(); }
float outputLevelDb()       { return playing.load() ? outDb.load() : -90.f; }
uint32_t streamPlayedMs() {
    const uint32_t ms = (streamTail.load() - streamOrigin.load()) * 1000u / AUDIO_SAMPLE_RATE;
    return ms > 90 ? ms - 90 : 0;   // menos lo que aun estaba en el DMA (~90 ms)
}
void  setVolumeDb(float db) { volDb = fmaxf(-30.f, fminf(0.f, db)); }
float volumeDb()            { return volDb.load(); }

}  // namespace audio
