#include "mic.h"

#include <algorithm>
#include <atomic>
#include <math.h>
#include <esp_adc/adc_continuous.h>
#include <esp_heap_caps.h>

#include "audio.h"
#include "config.h"
#include "pins.h"

namespace {

constexpr uint32_t FS        = MIC_SAMPLE_RATE;
constexpr size_t   BLOCK     = FS / 50;                    // 20 ms
constexpr uint32_t BLOCK_MS  = 20;
constexpr size_t   RING      = (size_t)FS * MIC_RECORD_SECONDS;
constexpr size_t   PREROLL   = FS * 3 / 10;                // 300 ms antes de detectar la voz
constexpr int      START_BLK = 3;                          // 60 ms de voz para empezar
constexpr int      HANG_BLK  = MIC_VAD_HANG_MS / BLOCK_MS;
constexpr uint32_t MIN_SPEECH_MS  = 250;                   // por debajo: ruido o palmada
constexpr uint32_t MAX_SPEECH_MS  = MIC_MAX_UTTER_MS;      // frase mas larga: se corta
constexpr uint32_t UNMUTE_HOLD_MS = 1000;                  // eco / AGC tras hablar el robot

// Ruido de fondo: percentil 30 del nivel en los ultimos 4 s, usando SOLO
// bloques "de silencio": ni durante una frase ni en los 2.5 s posteriores, ni
// mientras habla el robot. El AGC del MAX9814 baja la ganancia con cada sonido
// fuerte y la recupera en segundos; si el ruido siguiera esas bajadas, el
// ruido normal de la sala parecería voz al recuperarse la ganancia.
constexpr int      HIST_BLOCKS   = 200;    // 4 s
constexpr int      HIST_MIN      = 25;     // 0.5 s minimo antes de fiarse
constexpr uint32_t POST_HOLD_BLK = 125;    // 2.5 s sin actualizar tras una frase
// Cota de seguridad: percentil 20 de TODO lo oido en 10 s (no tapado). La voz
// siempre tiene huecos, asi que este valor nunca queda por debajo del ruido
// real: evita que el ruido de fondo se quede "congelado" demasiado bajo.
constexpr int      ALL_BLOCKS    = 500;    // 10 s

// Interrupcion (barge-in): sin cancelacion de eco, se compara lo que oye el
// microfono con lo que sale por el altavoz. El "acoplamiento" (mic - salida,
// en dB) se aprende mientras Jivo habla (percentil 30 de 5 s). Hay interrupcion
// si el microfono supera su eco esperado en MIC_BARGE_DB durante MIC_BARGE_MS.
constexpr int      ECHO_BLK   = 10;                        // ref = maximo de 200 ms (retraso DMA + sala)
constexpr int      COUPLE_BLK = 250;                       // 5 s
constexpr int      BARGE_BLK  = MIC_BARGE_MS / BLOCK_MS;
constexpr float    OUT_ACTIVE_DB = -55.f;                  // por debajo el altavoz esta "en pausa"

// Reposo valido de OUT del MAX9814 (datasheet: 1.25 V). Fuera de este rango
// el microfono no esta conectado o esta mal alimentado: no se generan eventos.
constexpr float BIAS_MIN_V = 0.7f;
constexpr float BIAS_MAX_V = 1.9f;

adc_continuous_handle_t adc   = nullptr;
adc_channel_t           chan  = ADC_CHANNEL_0;
QueueHandle_t           queue = nullptr;

std::atomic<float>    aLevel{-90.f}, aFloor{-50.f}, aLevel01{0.f}, aBias{0.f};
std::atomic<bool>     aVoice{false}, aMuted{false}, aMeter{false};
std::atomic<bool>     aHealthy{false};
std::atomic<uint32_t> holdUntil{0};
std::atomic<bool>     aBarge{false};       // frase empezada encima de la voz de Jivo

int16_t*              ring    = nullptr;   // ultimos MIC_RECORD_SECONDS (PSRAM)
int16_t*              replay  = nullptr;   // copia lineal de la ultima frase (PSRAM)
std::atomic<uint32_t> ringPos{0};          // muestras escritas (contador monotono)
std::atomic<uint32_t> uttStart{0}, uttEnd{0};
std::atomic<bool>     uttReady{false};

bool check(esp_err_t err, const char* step) {
    if (err == ESP_OK) return true;
    Serial.printf("[MIC] ERROR en %s: %s (0x%x)\n", step, esp_err_to_name(err), err);
    return false;
}

void pushEvent(const mic::Event& e) { xQueueSend(queue, &e, 0); }   // nunca bloquea

// Biquad sencillo (formulas RBJ)
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void highPass(float f, float q) { design(f, q, true); }
    void lowPass(float f, float q)  { design(f, q, false); }
    float run(float x) {
        float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
private:
    void design(float f, float q, bool hp) {
        const float w = 2.f * (float)M_PI * f / FS, c = cosf(w), al = sinf(w) / (2.f * q), a0 = 1.f + al;
        b0 = (hp ? (1.f + c) : (1.f - c)) * 0.5f / a0;
        b1 = (hp ? -(1.f + c) : (1.f - c)) / a0;
        b2 = b0;
        a1 = -2.f * c / a0;
        a2 = (1.f - al) / a0;
    }
};

// ---------------------------------------------------------------------------
// Detector de voz (VAD), bloques de 20 ms:
//   1. Filtro de banda de voz 200-3500 Hz (fuera zumbidos y ruido electrico).
//   2. Ruido de fondo = percentil 30 de los bloques de silencio (ver arriba).
//   3. Empieza si el nivel supera ruido + START_DB durante 60 ms.
//   4. Termina cuando el nivel suavizado (100 ms) pasa HANG ms por debajo de
//      ruido + STOP_DB (o al llegar al maximo).
//   5. Es voz solo si dura >= 250 ms y su nivel varia (silabas): modDb >= MIN_MOD.
// ---------------------------------------------------------------------------
struct Vad {
    Biquad   hp, lp;
    bool     active  = false;
    int      above   = 0;
    int      below   = 0;
    uint32_t blocks  = 0;
    float    peak    = -90.f;
    float    smooth  = -90.f;      // nivel suavizado para detectar el final
    double   sum = 0, sumSq = 0;
    float    floorDb = -40.f;
    float    hist[HIST_BLOCKS];
    int      histN = 0, histI = 0, sinceUpd = 0;
    float    quietDb = -40.f;      // percentil 30 de los bloques de silencio
    float    all[ALL_BLOCKS];
    int      allN = 0, allI = 0, allUpd = 0;
    float    allDb = -85.f;        // percentil 20 de todo (cota inferior)
    uint32_t quietBlocks = 0;      // bloques seguidos fuera de frase y sin tapar
    uint32_t meterMs = 0;

    // --- Interrupcion ---
    float    outHist[ECHO_BLK];
    int      outI = 0;
    float    dHist[COUPLE_BLK];
    int      dN = 0, dI = 0, dUpd = 0;
    float    coupling = NAN;       // mic - salida (dB) cuando solo se oye el eco
    uint32_t hits = 0;             // un bit por bloque: supero el eco
    float    ref = -90.f, excess = 0.f;

    // true = interrumpir. db = nivel del microfono en este bloque.
    bool bargeCheck(float db) {
        bool hit;
        if (ref > OUT_ACTIVE_DB) {
            const float d = db - ref;
            dHist[dI] = d; dI = (dI + 1) % COUPLE_BLK;
            if (dN < COUPLE_BLK) ++dN;
            if (dN >= 50 && ++dUpd >= 10) { dUpd = 0; coupling = percentile(dHist, dN, 30); }
            excess = isnan(coupling) ? 0.f : d - coupling;
            hit = !isnan(coupling) && excess > MIC_BARGE_DB;
        } else {                   // altavoz en pausa: cuenta lo que se oye sobre el ruido
            excess = db - floorDb;
            hit = excess > MIC_VAD_START_DB + 6.f;
        }
        hits = (hits << 1) | (hit ? 1u : 0u);
        const uint32_t mask = (1u << BARGE_BLK) - 1u;
        return __builtin_popcount(hits & mask) >= BARGE_BLK * 3 / 4;
    }

    // --- Palmadas: salto brusco + caida rapida (una silaba sube y se mantiene) ---
    float    recent[5] = {-90, -90, -90, -90, -90};
    int      recI = 0;
    bool     cand = false;
    int      candAge = 0;
    float    candPeak = -90.f;
    int      clapCount = 0;
    int      clapLoud  = 0;    // bloques con sonido sostenido desde la ultima palmada
    static constexpr int CLAP_MAX_LOUD_BLK = 8;   // 160 ms: eso ya es voz, no palmadas
    uint32_t lastClapMs = 0, refractUntil = 0, phraseStartMs = 0;

    void detectClaps(float db, uint32_t now) {
        float base = 0;
        for (int i = 0; i < 5; ++i) base += recent[i];
        base /= 5;
        // Una silaba fuerte o un golpe en plena charla no es una palmada: la
        // primera palmada necesita silencio antes, y si entre palmadas hay
        // sonido sostenido (voz), no eran palmadas (y la frase cuenta como voz).
        if (clapCount > 0 && !cand && now - lastClapMs > 60 && db > floorDb + MIC_VAD_START_DB) {
            if (++clapLoud >= CLAP_MAX_LOUD_BLK) { clapCount = 0; lastClapMs = 0; clapLoud = 0; }
        }
        if (!cand) {
            const bool quietBefore = clapCount > 0 || base < floorDb + MIC_VAD_STOP_DB;
            if (quietBefore && (int32_t)(now - refractUntil) >= 0 && db - base > MIC_CLAP_JUMP_DB && db > floorDb + MIC_CLAP_MIN_DB) {
                cand = true; candAge = 0; candPeak = db;
            }
        } else {
            ++candAge;
            if (candAge == 1) candPeak = fmaxf(candPeak, db);
            if (db <= candPeak - 8.f) {                  // cayo rapido: es una palmada
                ++clapCount; clapLoud = 0; lastClapMs = now; refractUntil = now + 120; cand = false;
            } else if (candAge >= 4) {
                cand = false;                            // se mantuvo: era voz
            }
        }
        if (clapCount > 0 && now - lastClapMs > 1100) {
            mic::Event e{};
            e.type  = mic::EventType::CLAPS;
            e.count = (uint8_t)(clapCount > 9 ? 9 : clapCount);
            pushEvent(e);
            clapCount = 0; clapLoud = 0;
        }
        recent[recI] = db; recI = (recI + 1) % 5;
    }

    Vad() {
        hp.highPass(200.f, 0.7071f); lp.lowPass(3500.f, 0.7071f); resetFloor();
        for (float& o : outHist) o = -90.f;
    }

    void resetFloor() {
        histN = histI = sinceUpd = 0; allN = allI = allUpd = 0;
        quietDb = -40.f; allDb = -85.f; quietBlocks = POST_HOLD_BLK;
    }

    static float percentile(const float* src, int n, int pct) {
        static float tmp[ALL_BLOCKS];
        for (int i = 0; i < n; ++i) tmp[i] = src[i];
        const int k = n * pct / 100;
        std::nth_element(tmp, tmp + k, tmp + n);
        return tmp[k];
    }

    void updateFloor() {
        float f = histN >= HIST_MIN ? quietDb : allDb;
        if (allN >= 100) f = fmaxf(f, allDb - 2.f);       // nunca por debajo del ruido real
        floorDb = fminf(-10.f, fmaxf(-85.f, f));
    }

    void trackQuiet(float db) {                            // solo bloques de silencio
        hist[histI] = db; histI = (histI + 1) % HIST_BLOCKS;
        if (histN < HIST_BLOCKS) ++histN;
        if (histN < HIST_MIN || ++sinceUpd < 10) return;  // cada 200 ms
        sinceUpd = 0;
        quietDb = percentile(hist, histN, 30);
        updateFloor();
    }

    void trackAll(float db) {                              // todo lo no tapado
        all[allI] = db; allI = (allI + 1) % ALL_BLOCKS;
        if (allN < ALL_BLOCKS) ++allN;
        if (allN < 100 || ++allUpd < 10) return;
        allUpd = 0;
        allDb = percentile(all, allN, 20);
        updateFloor();
    }

    void finish(uint32_t pos, bool forced) {
        active = false;
        aBarge = false;
        const uint32_t voiceBlocks = forced ? blocks : (blocks > (uint32_t)below ? blocks - below : 0);
        const uint32_t durMs = voiceBlocks * BLOCK_MS;
        const double   n     = blocks ? (double)blocks : 1.0;
        const double   mean  = sum / n;
        const float    mod   = (float)sqrt(fmax(0.0, sumSq / n - mean * mean));
        uint32_t tail = forced ? 0 : (uint32_t)below * BLOCK;
        tail = tail > FS / 10 ? tail - FS / 10 : 0;   // deja 100 ms de cola
        uttEnd = pos - tail;

        mic::Event e{};
        e.type       = mic::EventType::SPEECH_END;
        e.durationMs = durMs;
        e.peakDb     = peak;
        e.aboveDb    = peak - floorDb;
        e.modDb      = mod;
        // Si hubo palmadas durante la "frase", eran palmadas, no voz.
        const bool claps = clapCount > 0 || (lastClapMs && (int32_t)(lastClapMs - phraseStartMs) >= -300);
        e.isSpeech = !claps && durMs >= MIN_SPEECH_MS && mod >= MIC_VAD_MIN_MOD_DB && e.aboveDb >= MIC_VAD_START_DB;
        if (e.isSpeech) uttReady = true;
        pushEvent(e);
    }

    void process(const int16_t* s, size_t n, uint32_t pos) {
        double acc = 0;
        for (size_t i = 0; i < n; ++i) {
            const float f = lp.run(hp.run((float)s[i]));
            acc += (double)f * f;
        }
        const float rms = sqrtf((float)(acc / n));
        const float db  = rms > 1.f ? 20.f * log10f(rms / 32768.f) : -90.f;

        const uint32_t now     = millis();
        const bool     healthy = aHealthy.load();
        const bool     byRobot = aMuted.load() || (int32_t)(now - holdUntil.load()) < 0;
        const bool     muted   = !healthy || (byRobot && !aBarge.load());

        // Eco esperado: lo mas fuerte que salio por el altavoz en los ultimos 200 ms
        const float outNow = audio::outputLevelDb();
        outHist[outI] = outNow; outI = (outI + 1) % ECHO_BLK;
        ref = -90.f;
        for (int i = 0; i < ECHO_BLK; ++i) ref = fmaxf(ref, outHist[i]);
        bool barge = false;
        if (healthy && aMuted.load() && !aBarge.load()) {
            barge = bargeCheck(db);
            // Calibracion (medidor encendido): cada bloque "E mic salida", sin interrumpir
            if (aMeter.load()) Serial.printf("E %.1f %.1f\n", db, outNow);
            if (aMeter.load() || !MIC_BARGE_VOICE) barge = false;
        } else hits = 0;

        smooth = smooth + (db - smooth) * 0.2f;   // ~100 ms

        // Solo se aprende el ruido tras 2.5 s seguidos de silencio "de verdad"
        if (!muted) trackAll(db);
        if (muted || active) quietBlocks = 0;
        else if (++quietBlocks >= POST_HOLD_BLK) trackQuiet(db);

        if (muted) { cand = false; clapCount = 0; }
        else       detectClaps(db, now);

        if (barge) {   // hablan encima de Jivo: la frase empezo hace MIC_BARGE_MS
            aBarge = true; hits = 0;
            active = true; above = below = 0; blocks = BARGE_BLK; peak = db; sum = 0; sumSq = 0; smooth = db;
            phraseStartMs = now - MIC_BARGE_MS;
            const uint32_t back = BARGE_BLK * BLOCK + PREROLL;
            uttStart = pos > back ? pos - back : 0;
            mic::Event e{};
            e.type = mic::EventType::BARGE_IN; e.peakDb = db; e.aboveDb = excess;
            pushEvent(e);
        } else if (muted) {   // el robot habla o no hay microfono: sin eventos, se descarta lo que hubiera
            active = false; above = below = 0;
        } else if (!active) {
            above = db > floorDb + MIC_VAD_START_DB ? above + 1 : 0;
            if (above >= START_BLK) {
                active = true; below = 0; blocks = START_BLK; peak = db; sum = 0; sumSq = 0; smooth = db;
                phraseStartMs = now - START_BLK * BLOCK_MS;
                const uint32_t back = START_BLK * BLOCK + PREROLL;
                uttStart = pos > back ? pos - back : 0;
                mic::Event e{};
                e.type = mic::EventType::SPEECH_START; e.peakDb = db; e.aboveDb = db - floorDb;
                pushEvent(e);
            }
        } else {
            ++blocks;
            peak  = fmaxf(peak, db);
            sum  += db; sumSq += (double)db * db;
            below = smooth < floorDb + MIC_VAD_STOP_DB ? below + 1 : 0;
            if (below >= HANG_BLK)                   finish(pos, false);
            else if (blocks * BLOCK_MS >= MAX_SPEECH_MS) finish(pos, true);
        }

        aLevel   = db;
        aFloor   = floorDb;
        aVoice   = active;
        float l  = (db - (floorDb + 4.f)) / 24.f;
        aLevel01 = l < 0.f ? 0.f : (l > 1.f ? 1.f : l);

        if (aMeter.load() && now - meterMs >= 200) {
            meterMs = now;
            char bar[26];
            int  k = (int)(aLevel01.load() * 24.f + 0.5f);
            for (int i = 0; i < 24; ++i) bar[i] = i < k ? '#' : '.';
            bar[24] = 0;
            Serial.printf("[MIC] %6.1f dB | ruido %6.1f | +%4.1f | reposo %.2f V | %s %s%s\n", db, floorDb,
                          db - floorDb, aBias.load(), bar, active ? "VOZ" : "   ",
                          !healthy ? " (SIN MICROFONO)" : (muted ? " (tapado)" : ""));
            if (byRobot && healthy)
                Serial.printf("[ECO] salida %6.1f dB | acoplamiento %6.1f | exceso %+5.1f (umbral %.0f)%s\n", ref,
                              coupling, excess, MIC_BARGE_DB, aBarge.load() ? " INTERRUMPE" : "");
        }
    }
};

Vad vad;

void micTask(void*) {
    static uint8_t raw[BLOCK * SOC_ADC_DIGI_RESULT_BYTES];
    static int16_t blk[BLOCK];
    size_t   nBlk    = 0;
    float    dc      = 0.f;
    bool     dcInit  = false;
    int      health  = -1;            // -1 sin evaluar, 0 mal, 1 bien
    uint32_t checkMs = millis() + 1500;

    for (;;) {
        uint32_t got = 0;
        esp_err_t err = adc_continuous_read(adc, raw, sizeof(raw), &got, 100);
        if (err == ESP_ERR_TIMEOUT) continue;
        if (err != ESP_OK) {
            Serial.printf("[MIC] lectura ADC: %s\n", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        for (uint32_t i = 0; i + SOC_ADC_DIGI_RESULT_BYTES <= got; i += SOC_ADC_DIGI_RESULT_BYTES) {
            const adc_digi_output_data_t* d = (const adc_digi_output_data_t*)&raw[i];
            if (d->type2.channel != chan) continue;
            const uint32_t x = d->type2.data;

            // Quitar el nivel de reposo (~1.25 V) con un filtro muy lento
            if (!dcInit) { dc = (float)x; dcInit = true; }
            dc += 0.0005f * ((float)x - dc);
            const float   s = ((float)x - dc) * MIC_DIGITAL_GAIN;
            const int16_t v = (int16_t)(s > 32767.f ? 32767 : (s < -32768.f ? -32768 : s));

            const uint32_t pos = ringPos.load();
            ring[pos % RING] = v;
            ringPos = pos + 1;

            blk[nBlk++] = v;
            if (nBlk == BLOCK) { vad.process(blk, BLOCK, pos + 1); nBlk = 0; }
        }
        aBias = dc * 3.1f / 4095.f;   // aproximado (atenuacion 12 dB, sin calibrar)

        // Comprobacion de conexion cada 2 s (avisa solo al cambiar): se puede
        // conectar el microfono con el robot encendido.
        if ((int32_t)(millis() - checkMs) >= 0) {
            checkMs = millis() + 2000;
            const float b  = aBias.load();
            const int   ok = (b >= BIAS_MIN_V && b <= BIAS_MAX_V) ? 1 : 0;
            if (ok != health) {
                health   = ok;
                aHealthy = ok;
                if (ok) {
                    vad.resetFloor();
                    Serial.printf("[MIC] OK: microfono detectado (reposo %.2f V)\n", b);
                } else if (b < BIAS_MIN_V) {
                    Serial.printf("[MIC] AVISO: reposo %.2f V (deberia ser ~1.25 V) -> microfono no conectado: "
                                  "revisa VDD->3V3, GND y OUT->GPIO %d\n", b, PIN_MIC_OUT);
                } else {
                    Serial.printf("[MIC] AVISO: reposo %.2f V (deberia ser ~1.25 V) -> revisa que VDD sea 3V3\n", b);
                }
            }
        }
    }
}

}  // namespace

// =============================================================================
namespace mic {

bool begin() {
    if (adc) return true;

    adc_unit_t unit;
    if (!check(adc_continuous_io_to_channel(PIN_MIC_OUT, &unit, &chan), "GPIO -> canal ADC")) return false;
    if (unit != ADC_UNIT_1) {
        Serial.printf("[MIC] ERROR: GPIO %d no es ADC1 (ADC2 no funciona con WiFi)\n", PIN_MIC_OUT);
        return false;
    }

    ring   = (int16_t*)heap_caps_calloc(RING, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    replay = (int16_t*)heap_caps_calloc(RING, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    queue  = xQueueCreate(8, sizeof(Event));
    if (!ring || !replay || !queue) {
        Serial.println(F("[MIC] ERROR: sin memoria (PSRAM) para la grabacion"));
        return false;
    }

    adc_continuous_handle_cfg_t hcfg = {};
    hcfg.max_store_buf_size = 4096;
    hcfg.conv_frame_size    = BLOCK * SOC_ADC_DIGI_RESULT_BYTES;
    if (!check(adc_continuous_new_handle(&hcfg, &adc), "adc_continuous_new_handle")) { adc = nullptr; return false; }

    adc_digi_pattern_config_t pat = {};
    pat.atten     = ADC_ATTEN_DB_12;           // rango ~0-3.1 V (OUT oscila 0.25-2.25 V)
    pat.channel   = chan;
    pat.unit      = ADC_UNIT_1;
    pat.bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;  // 12 bit

    adc_continuous_config_t cfg = {};
    cfg.pattern_num    = 1;
    cfg.adc_pattern    = &pat;
    cfg.sample_freq_hz = FS;
    cfg.conv_mode      = ADC_CONV_SINGLE_UNIT_1;
    cfg.format         = ADC_DIGI_OUTPUT_FORMAT_TYPE2;

    if (!check(adc_continuous_config(adc, &cfg), "adc_continuous_config") ||
        !check(adc_continuous_start(adc), "adc_continuous_start")) {
        adc_continuous_deinit(adc); adc = nullptr; return false;
    }
    if (xTaskCreatePinnedToCore(micTask, "mic", 4096, nullptr, MIC_TASK_PRIORITY, nullptr, 0) != pdPASS) {
        Serial.println(F("[MIC] ERROR: no se pudo crear la tarea"));
        return false;
    }
    return true;
}

bool poll(Event& e) { return queue && xQueueReceive(queue, &e, 0) == pdPASS; }

void setMuted(bool muted) {
    if (!muted && aMuted.load()) holdUntil = millis() + UNMUTE_HOLD_MS;
    aMuted = muted;
}

float levelDb()      { return aLevel.load(); }
float noiseFloorDb() { return aFloor.load(); }
float level01()      { return aLevel01.load(); }
bool  voiceActive()  { return aVoice.load(); }
float biasVolts()    { return aBias.load(); }
void  setMeter(bool on) { aMeter = on; }
bool  meter()        { return aMeter.load(); }

bool lastUtterance(audio::Clip& out) {
    if (!uttReady.load()) return false;
    uint32_t s = uttStart.load(), e = uttEnd.load();
    const uint32_t now = ringPos.load();
    if (now - s > RING) s = now - RING;   // lo mas antiguo ya se sobrescribio
    if (e <= s) return false;
    const size_t n = min((size_t)(e - s), RING);

    int peak = 1;
    for (size_t i = 0; i < n; ++i) {
        replay[i] = ring[(s + i) % RING];
        peak = max(peak, abs((int)replay[i]));
    }
    const float g = fminf(8.f, 23197.f / peak);   // pico a -3 dBFS (maximo x8)
    for (size_t i = 0; i < n; ++i) replay[i] = (int16_t)(replay[i] * g);

    out.samples = replay;
    out.count   = n;
    out.text    = "(tu ultima frase)";
    return true;
}

bool currentPhrase(audio::Clip& out) {
    if (!aVoice.load()) return false;
    uint32_t s = uttStart.load();
    const uint32_t e = ringPos.load();
    if (e - s > RING) s = e - RING;
    if (e <= s) return false;
    const size_t n = min((size_t)(e - s), RING);
    for (size_t i = 0; i < n; ++i) replay[i] = ring[(s + i) % RING];
    out.samples = replay;
    out.count   = n;
    out.text    = "(frase en curso)";
    return true;
}

uint32_t phraseStartPos() { return uttStart.load(); }
uint32_t lastPhraseEnd()  { return uttEnd.load(); }

size_t read(uint32_t& pos, int16_t* out, size_t max) {
    if (!ring) return 0;
    const uint32_t end = ringPos.load();
    if (end - pos > RING) pos = end - RING;   // lo mas antiguo ya se sobrescribio
    size_t n = end - pos;
    if (n > max) n = max;
    for (size_t i = 0; i < n; ++i) out[i] = ring[(pos + i) % RING];
    pos += n;
    return n;
}

void dump(Print& out, uint32_t ms) {
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!ring) return;
    size_t n = min((size_t)(FS * ms / 1000), RING);
    const uint32_t end = ringPos.load();
    const uint32_t start = end - n;
    out.printf("[DUMP] BEGIN %u %u\n", (unsigned)n, (unsigned)FS);
    char line[80];
    size_t li = 0;
    uint8_t tri[3]; int ti = 0;
    auto flushTri = [&](int cnt) {
        uint32_t v = (tri[0] << 16) | ((cnt > 1 ? tri[1] : 0) << 8) | (cnt > 2 ? tri[2] : 0);
        line[li++] = B64[(v >> 18) & 63];
        line[li++] = B64[(v >> 12) & 63];
        line[li++] = cnt > 1 ? B64[(v >> 6) & 63] : '=';
        line[li++] = cnt > 2 ? B64[v & 63] : '=';
        if (li >= 76) { line[li] = 0; out.println(line); li = 0; }
    };
    for (size_t i = 0; i < n; ++i) {
        const int16_t v = ring[(start + i) % RING];
        const uint8_t b[2] = {(uint8_t)(v & 0xFF), (uint8_t)((v >> 8) & 0xFF)};
        for (int k = 0; k < 2; ++k) {
            tri[ti++] = b[k];
            if (ti == 3) { flushTri(3); ti = 0; }
        }
    }
    if (ti) flushTri(ti);
    if (li) { line[li] = 0; out.println(line); }
    out.println(F("[DUMP] END"));
}

}  // namespace mic
