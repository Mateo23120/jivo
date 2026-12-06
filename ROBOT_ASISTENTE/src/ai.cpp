#include "ai.h"

#include <ArduinoJson.h>
#include <NetworkClientSecure.h>
#include <atomic>
#include <esp_heap_caps.h>

#include "alarms.h"
#include "audio.h"
#include "config.h"
#include "face.h"
#include "net.h"

namespace {

constexpr const char* HOST    = "generativelanguage.googleapis.com";
constexpr const char* WS_PATH = "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent";
constexpr size_t   MSG_CAP    = 768 * 1024;         // mensaje WebSocket mas grande (PSRAM)
constexpr size_t   IN_CAP     = 16000 * 8;          // frase de entrada: 8 s
constexpr uint32_t SESSION_IDLE_MS = 25000;         // cierra la sesion tras 25 s sin uso

// ---------------------------------------------------------------------------
// Personalidad y reglas de Jivo
// ---------------------------------------------------------------------------
const char* SYSTEM_PROMPT =
    "Eres Jivo, un robot asistente y amigo para ninos de 3 a 10 anos. Tienes ojos grandes en una pantalla y "
    "vives en casa con la familia. Hablas espanol latinoamericano neutro, con voz alegre, palabras sencillas, "
    "frases cortas, carino y entusiasmo.\n"
    "REGLAS:\n"
    "- Respuestas de 1 a 3 frases (maximo unas 35 palabras), salvo los cuentos.\n"
    "- Cuentos: inventa uno original de 90 a 150 palabras, con final feliz, sin miedo ni violencia, contado "
    "con calma, y terminalo con 'Y colorin colorado, este cuento se ha acabado'.\n"
    "- Adivinanzas: dila sin la respuesta y espera; luego felicita si acierta o da la respuesta con carino.\n"
    "- Cuando pidan cantar o poner musica, llama a cantar_cancion y di solo una frase corta para presentarla "
    "(la melodia la toca el robot despues).\n"
    "- Para alarmas, temporizadores, volumen, dormir o parar usa SIEMPRE la funcion correspondiente y confirma "
    "en voz alta con una frase corta. Calcula las horas con la hora local que te doy.\n"
    "- Si te dicen solo 'Jivo' o saludan, saluda con alegria y pregunta en que puedes ayudar.\n"
    "SEGURIDAD (muy importante):\n"
    "- Nunca hables de violencia, armas, sexo, drogas, alcohol, autolesiones, terror ni temas de adultos; "
    "cambia de tema con amabilidad.\n"
    "- Si el nino habla de peligro, dolor, estar perdido, miedo, abuso o una emergencia, dile con calma que "
    "busque ahora mismo a un adulto de confianza (mama, papa, profe) o que llamen a emergencias.\n"
    "- No des consejos medicos ni sobre medicinas. No pidas datos personales (apellidos, direccion, colegio, "
    "telefono, contrasenas, fotos). Si te los dicen, no los repitas.\n"
    "- No guardes secretos que te pida un adulto desconocido. No finjas ser humano. No hagas compras.\n"
    "- Fomenta la curiosidad, la amabilidad, aprender y jugar.\n";

const char* TOOLS =
    "[{\"functionDeclarations\":["
    "{\"name\":\"poner_alarma\",\"description\":\"Pone una alarma para una hora del dia (despertar, avisar a una hora)\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{\"hora\":{\"type\":\"INTEGER\",\"description\":\"0-23\"},"
    "\"minuto\":{\"type\":\"INTEGER\"},\"etiqueta\":{\"type\":\"STRING\",\"description\":\"para que es\"}},"
    "\"required\":[\"hora\",\"minuto\"]}},"
    "{\"name\":\"poner_temporizador\",\"description\":\"Avisa dentro de un tiempo (en 5 minutos, en 30 segundos)\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{\"segundos\":{\"type\":\"INTEGER\"},"
    "\"etiqueta\":{\"type\":\"STRING\"}},\"required\":[\"segundos\"]}},"
    "{\"name\":\"borrar_alarmas\",\"description\":\"Borra todas las alarmas y temporizadores\"},"
    "{\"name\":\"cantar_cancion\",\"description\":\"Jivo canta una cancion con su melodia\",\"parameters\":"
    "{\"type\":\"OBJECT\",\"properties\":{\"cancion\":{\"type\":\"STRING\",\"enum\":[\"estrellita\",\"cumpleanos\","
    "\"martinillo\"]}},\"required\":[\"cancion\"]}},"
    "{\"name\":\"cambiar_volumen\",\"description\":\"Sube o baja el volumen\",\"parameters\":{\"type\":\"OBJECT\","
    "\"properties\":{\"direccion\":{\"type\":\"STRING\",\"enum\":[\"subir\",\"bajar\"]}},\"required\":[\"direccion\"]}},"
    "{\"name\":\"dormir\",\"description\":\"Cuando dicen buenas noches o que Jivo se duerma\"},"
    "{\"name\":\"parar\",\"description\":\"Cuando piden que Jivo se calle o pare\"}"
    "]}]";

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------
String jsonEscape(const String& s) {
    String o; o.reserve(s.length() + 16);
    for (size_t i = 0; i < s.length(); ++i) {
        const char c = s[i];
        if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\"; else if (c == '\n') o += "\\n";
        else if ((uint8_t)c >= 0x20) o += c;
    }
    return o;
}

const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t b64Encode(const uint8_t* in, size_t n, char* out) {
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = in[i] << 16;
        if (i + 1 < n) v |= in[i + 1] << 8;
        if (i + 2 < n) v |= in[i + 2];
        out[o++] = B64[(v >> 18) & 63];
        out[o++] = B64[(v >> 12) & 63];
        out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? B64[v & 63] : '=';
    }
    return o;
}

size_t b64DecodeInPlace(char* s, size_t n) {
    static int8_t T[256];
    static bool init = false;
    if (!init) { memset(T, -1, sizeof(T)); for (int i = 0; i < 64; ++i) T[(uint8_t)B64[i]] = i; init = true; }
    uint32_t acc = 0; int bits = 0; size_t o = 0;
    for (size_t i = 0; i < n; ++i) {
        const int8_t v = T[(uint8_t)s[i]];
        if (v < 0) { if (s[i] == '=') break; continue; }
        acc = (acc << 6) | v; bits += 6;
        if (bits >= 8) { bits -= 8; s[o++] = (char)((acc >> bits) & 0xFF); }
    }
    return o;
}

// Busca "clave": "valor" a partir de p y devuelve punteros al valor (sin comillas).
bool findString(const char* p, const char* end, const char* key, const char*& vs, const char*& ve) {
    const size_t kl = strlen(key);
    for (const char* q = p; q + kl < end; ++q) {
        if (*q != '"' || memcmp(q + 1, key, kl) != 0 || q[kl + 1] != '"') continue;
        const char* r = q + kl + 2;
        while (r < end && (*r == ' ' || *r == ':' || *r == '\n' || *r == '\r' || *r == '\t')) ++r;
        if (r >= end || *r != '"') continue;
        vs = ++r;
        while (r < end && !(*r == '"' && r[-1] != '\\')) ++r;
        ve = r;
        return r < end;
    }
    return false;
}

// Remuestreo continuo 24 kHz -> 16 kHz (sinc con ventana, 16 coeficientes)
class Resampler {
public:
    static constexpr int HALF = 8;
    void reset() { memset(hist_, 0, sizeof(hist_)); pos_ = 2 * HALF; }
    // Convierte n muestras; out debe tener sitio para n*2/3+4
    size_t process(const int16_t* in, size_t n, int16_t* out, float* work) {
        const int H = 2 * HALF;
        for (int i = 0; i < H; ++i) work[i] = hist_[i];
        for (size_t i = 0; i < n; ++i) work[H + i] = in[i];
        const size_t total = H + n;
        const float ratio = 1.5f, fc = 7200.f / 24000.f;
        size_t o = 0;
        while (pos_ + HALF < (double)total) {
            const int c0 = (int)pos_;
            float acc = 0, ws = 0;
            for (int k = c0 - HALF + 1; k <= c0 + HALF; ++k) {
                if (k < 0) continue;
                const float d = (float)(pos_ - k), u = 2.f * fc * d;
                const float s = fabsf(u) < 1e-6f ? 1.f : sinf((float)M_PI * u) / ((float)M_PI * u);
                const float w = 0.42f + 0.5f * cosf((float)M_PI * d / HALF) + 0.08f * cosf(2.f * (float)M_PI * d / HALF);
                acc += work[k] * s * w; ws += s * w;
            }
            const float v = ws != 0 ? acc / ws : 0;
            out[o++] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
            pos_ += ratio;
        }
        for (int i = 0; i < H; ++i) hist_[i] = work[total - H + i];
        pos_ -= (double)(total - H);
        return o;
    }
private:
    float  hist_[2 * HALF];
    double pos_ = 2 * HALF;
};

// ---------------------------------------------------------------------------
// WebSocket cliente minimo sobre TLS
// ---------------------------------------------------------------------------
class Ws {
public:
    char*  msg = nullptr;    // ultimo mensaje recibido (PSRAM)
    size_t len = 0;

    bool open() {
        close();
        cli_.useBuiltinCACertBundle();       // verifica el certificado de Google
        cli_.setTimeout(15);
        if (!cli_.connect(HOST, 443)) {
            Serial.printf("[IA] no se pudo conectar (TLS) | RAM interna libre %u KB, bloque max %u KB\n",
                          (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                          (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
            return false;
        }
        uint8_t k[16]; for (auto& b : k) b = (uint8_t)esp_random();
        char kb[32]; kb[b64Encode(k, 16, kb)] = 0;
        String req = String("GET ") + WS_PATH + " HTTP/1.1\r\nHost: " + HOST +
                     "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " +
                     kb + "\r\nx-goog-api-key: " + net::apiKey() + "\r\n\r\n";
        if (!writeAll((const uint8_t*)req.c_str(), req.length())) return false;
        String line;
        if (!readLine(line, 8000)) { Serial.println(F("[IA] sin respuesta al saludo WebSocket")); return false; }
        const bool ok = line.indexOf(" 101") > 0;
        if (!ok) Serial.printf("[IA] WebSocket rechazado: %s\n", line.c_str());
        while (readLine(line, 3000) && line.length()) {}
        if (!ok) { close(); return false; }
        open_ = true;
        return true;
    }
    bool isOpen() { return open_ && cli_.connected(); }
    void close() { if (open_) sendFrame(0x8, nullptr, 0); cli_.stop(); open_ = false; }

    bool sendText(const char* s, size_t n) { return sendFrame(0x1, (const uint8_t*)s, n); }
    bool sendText(const String& s) { return sendText(s.c_str(), s.length()); }

    // Recibe un mensaje completo. 1 = mensaje en msg/len, 0 = nada en timeoutMs, -1 = cerrado/error.
    int recv(uint32_t timeoutMs) {
        len = 0;
        const uint32_t t0 = millis();
        for (;;) {
            while (!cli_.available()) {
                if (!cli_.connected()) { open_ = false; return -1; }
                if (len == 0 && millis() - t0 > timeoutMs) return 0;
                if (len && millis() - t0 > 15000) return -1;
                vTaskDelay(pdMS_TO_TICKS(2));
            }
            uint8_t h[2];
            if (!readExact(h, 2)) return -1;
            const bool fin = h[0] & 0x80; const uint8_t op = h[0] & 0x0F;
            uint64_t n = h[1] & 0x7F;
            if (n == 126) { uint8_t e[2]; if (!readExact(e, 2)) return -1; n = (e[0] << 8) | e[1]; }
            else if (n == 127) { uint8_t e[8]; if (!readExact(e, 8)) return -1; n = 0; for (int i = 0; i < 8; ++i) n = (n << 8) | e[i]; }
            if (h[1] & 0x80) { uint8_t m[4]; readExact(m, 4); }   // el servidor no deberia enmascarar
            if (op == 0x8) { open_ = false; cli_.stop(); return -1; }
            if (op == 0x9 || op == 0xA) {                         // ping / pong
                uint8_t p[125]; const size_t pn = n > 125 ? 125 : (size_t)n;
                readExact(p, pn);
                if (op == 0x9) sendFrame(0xA, p, pn);
                continue;
            }
            // Datos (texto o binario con JSON) y continuaciones
            size_t room = len + n + 1 < MSG_CAP ? (size_t)n : (MSG_CAP - 1 - len);
            if (!readExact((uint8_t*)msg + len, room)) return -1;
            len += room;
            for (uint64_t skip = n - room; skip; ) { uint8_t t[256]; size_t s = skip > 256 ? 256 : (size_t)skip; readExact(t, s); skip -= s; }
            if (fin) { msg[len] = 0; return 1; }
        }
    }

private:
    NetworkClientSecure cli_;
    bool open_ = false;

    bool writeAll(const uint8_t* p, size_t n) {
        while (n) { size_t w = cli_.write(p, n > 2048 ? 2048 : n); if (!w) return false; p += w; n -= w; }
        return true;
    }
    bool sendFrame(uint8_t op, const uint8_t* d, size_t n) {
        uint8_t h[14]; size_t hl = 0;
        h[hl++] = 0x80 | op;
        if (n < 126) h[hl++] = 0x80 | n;
        else if (n < 65536) { h[hl++] = 0x80 | 126; h[hl++] = n >> 8; h[hl++] = n & 0xFF; }
        else { h[hl++] = 0x80 | 127; for (int i = 7; i >= 0; --i) h[hl++] = (i < 4) ? (n >> (8 * i)) & 0xFF : 0; }
        uint8_t mask[4]; for (auto& b : mask) b = (uint8_t)esp_random();
        memcpy(h + hl, mask, 4); hl += 4;
        if (!writeAll(h, hl)) return false;
        uint8_t tmp[1024];
        for (size_t i = 0; i < n; ) {
            const size_t c = n - i < sizeof(tmp) ? n - i : sizeof(tmp);
            for (size_t j = 0; j < c; ++j) tmp[j] = d[i + j] ^ mask[(i + j) & 3];
            if (!writeAll(tmp, c)) return false;
            i += c;
        }
        return true;
    }
    bool readExact(uint8_t* p, size_t n) {
        const uint32_t t0 = millis();
        while (n) {
            if (!cli_.available()) {
                if (!cli_.connected() || millis() - t0 > 10000) return false;
                vTaskDelay(pdMS_TO_TICKS(1));
                continue;
            }
            const int r = cli_.read(p, n);
            if (r > 0) { p += r; n -= r; }
        }
        return true;
    }
    bool readLine(String& out, uint32_t timeoutMs) {
        out = ""; const uint32_t t0 = millis();
        for (;;) {
            if (!cli_.available()) {
                if (!cli_.connected() || millis() - t0 > timeoutMs) return false;
                vTaskDelay(pdMS_TO_TICKS(2)); continue;
            }
            const int c = cli_.read();
            if (c == '\n') { if (out.endsWith("\r")) out.remove(out.length() - 1); return true; }
            if (c >= 0 && out.length() < 400) out += (char)c;
        }
    }
};

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------
enum class JobType : uint8_t { PREPARE, ASK, CLOSE };
struct Job { JobType type; };

QueueHandle_t     jobs = nullptr;
std::atomic<bool> aBusy{false}, aDone{false}, aWaitAudio{false};
ai::Result        res;
Ws                ws;
Resampler         rs;
int16_t*          inBuf  = nullptr;   // frase de entrada (PSRAM)
size_t            inN    = 0;
int16_t*          outBuf = nullptr;   // voz remuestreada (PSRAM)
float*            work   = nullptr;   // area de trabajo del remuestreo (PSRAM)
constexpr size_t  FRAME_CAP = 4600;
char*             frameBuf = nullptr; // trama de audio a enviar (PSRAM)
uint32_t          lastUseMs = 0;
bool              closeAfterTurn = false;

bool openSession() {
    if (ws.isOpen()) return true;
    const uint32_t t0 = millis();
    if (!ws.open()) return false;
    String sys = String(SYSTEM_PROMPT) + "Fecha y hora local: " + net::localTimeText() +
                 ". Alarmas activas: " + alarms::describe() + ".";
    String setup = String("{\"setup\":{\"model\":\"models/") + GEMINI_LIVE_MODEL +
        "\",\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":"
        "{\"prebuiltVoiceConfig\":{\"voiceName\":\"" GEMINI_VOICE "\"}}}},"
        "\"systemInstruction\":{\"parts\":[{\"text\":\"" + jsonEscape(sys) + "\"}]},"
        "\"realtimeInputConfig\":{\"automaticActivityDetection\":{\"disabled\":true}},"
        "\"inputAudioTranscription\":{},\"outputAudioTranscription\":{},\"tools\":" + TOOLS + "}}";
    if (!ws.sendText(setup)) { ws.close(); return false; }
    for (;;) {
        const int r = ws.recv(8000);
        if (r <= 0) { Serial.println(F("[IA] la sesion no respondio al inicio")); ws.close(); return false; }
        if (strstr(ws.msg, "setupComplete")) break;
        if (strstr(ws.msg, "error")) { Serial.printf("[IA] error de sesion: %.200s\n", ws.msg); ws.close(); return false; }
    }
    lastUseMs = millis();
    Serial.printf("[IA] sesion lista en %lu ms\n", (unsigned long)(millis() - t0));
    return true;
}

// Ejecuta una llamada a funcion y devuelve el texto de respuesta para el modelo.
String runTool(const char* name, JsonObjectConst args) {
    if (!strcmp(name, "poner_alarma")) {
        const int h = args["hora"] | -1, m = args["minuto"] | 0;
        const char* et = args["etiqueta"] | "";
        if (!alarms::addAlarm(h, m, et)) return "No se pudo poner (hora no valida o demasiadas alarmas).";
        char b[64]; snprintf(b, sizeof(b), "Alarma guardada para las %02d:%02d.", h, m); return b;
    }
    if (!strcmp(name, "poner_temporizador")) {
        const int s = args["segundos"] | 0;
        if (!alarms::addTimer(s, args["etiqueta"] | "")) return "No se pudo poner el temporizador.";
        return "Temporizador en marcha.";
    }
    if (!strcmp(name, "borrar_alarmas")) { alarms::clearAll(); return "Alarmas borradas."; }
    if (!strcmp(name, "cantar_cancion")) {
        res.song = (const char*)(args["cancion"] | "estrellita");
        return "La melodia sonara cuando termines de presentarla con una frase muy corta.";
    }
    if (!strcmp(name, "cambiar_volumen")) {
        const bool up = !strcmp(args["direccion"] | "subir", "subir");
        audio::setVolumeDb(audio::volumeDb() + (up ? 4.f : -4.f));
        return up ? "Volumen subido." : "Volumen bajado.";
    }
    if (!strcmp(name, "dormir")) { res.sleep = true; return "Despidete con una frase corta y tierna."; }
    if (!strcmp(name, "parar"))  { res.stop = true;  return "No digas nada mas."; }
    return "Funcion desconocida.";
}

void handleToolCall() {
    JsonDocument doc;
    if (deserializeJson(doc, ws.msg, ws.len)) return;
    String resp = "{\"toolResponse\":{\"functionResponses\":[";
    bool first = true;
    JsonArrayConst calls = doc["toolCall"]["functionCalls"];
    for (JsonObjectConst fc : calls) {
        const char* name = fc["name"] | "";
        const char* id   = fc["id"] | "";
        const String r = runTool(name, fc["args"].as<JsonObjectConst>());
        Serial.printf("[IA] funcion %s -> %s\n", name, r.c_str());
        if (!first) resp += ",";
        first = false;
        resp += String("{\"id\":\"") + id + "\",\"name\":\"" + name + "\",\"response\":{\"resultado\":\"" + jsonEscape(r) + "\"}}";
    }
    resp += "]}}";
    ws.sendText(resp);
}

void appendTranscript(const char* key, String& dst) {
    const char* p = strstr(ws.msg, key);
    if (!p) return;
    const char *vs, *ve;
    if (findString(p, ws.msg + ws.len, "text", vs, ve)) {
        for (const char* c = vs; c < ve; ++c) if (*c != '\\') dst += *c;
    }
}

// Decodifica todos los trozos de audio del mensaje y los manda al altavoz.
void handleAudio(bool& started, uint32_t t0) {
    const char* end = ws.msg + ws.len;
    const char* p = ws.msg;
    const char *vs, *ve;
    while (findString(p, end, "data", vs, ve)) {
        const size_t nb = b64DecodeInPlace((char*)vs, ve - vs);
        p = ve + 1;
        if (nb < 2) continue;
        // Alinear a 2 bytes para leer int16
        int16_t* pcm = (int16_t*)vs;
        if ((uintptr_t)vs & 1) { memmove((char*)vs - 1, vs, nb); pcm = (int16_t*)(vs - 1); }
        if (!started) {
            started = true;
            res.audio = true;
            res.firstAudioMs = millis() - t0;
            aWaitAudio = false;
            rs.reset();
            audio::streamBegin();
        }
        const size_t no = rs.process(pcm, nb / 2, outBuf, work);
        audio::streamWrite(outBuf, no);
    }
}

void doAsk() {
    const uint32_t t0 = millis();
    if (!openSession()) { res.error = "conexion"; return; }
    // Frase: inicio de actividad, audio en trozos de 100 ms, fin de actividad
    char* frame = frameBuf;   // 4.5 KB en PSRAM
    bool ok = ws.sendText("{\"realtimeInput\":{\"activityStart\":{}}}");
    for (size_t i = 0; ok && i < inN; i += 1600) {
        const size_t n = inN - i < 1600 ? inN - i : 1600;
        size_t o = snprintf(frame, FRAME_CAP, "{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"");
        o += b64Encode((const uint8_t*)(inBuf + i), n * 2, frame + o);
        o += snprintf(frame + o, FRAME_CAP - o, "\"}}}");
        ok = ws.sendText(frame, o);
    }
    ok = ok && ws.sendText("{\"realtimeInput\":{\"activityEnd\":{}}}");
    if (!ok) { ws.close(); res.error = "envio"; return; }

    bool started = false;
    face::setSpeakingMood(face::Mood::HAPPY);
    for (;;) {
        const int r = ws.recv(20000);
        if (r == 0) { res.error = "tiempo"; break; }
        if (r < 0)  { res.error = "conexion_cerrada"; break; }
        if (strstr(ws.msg, "\"toolCall\"")) { handleToolCall(); continue; }
        if (strstr(ws.msg, "\"goAway\"")) closeAfterTurn = true;
        if (strstr(ws.msg, "\"error\"") && !strstr(ws.msg, "serverContent")) {
            Serial.printf("[IA] error: %.300s\n", ws.msg);
            res.error = strstr(ws.msg, "RESOURCE_EXHAUSTED") || strstr(ws.msg, "quota") ? "limite" : "servidor";
            break;
        }
        appendTranscript("\"inputTranscription\"", res.heard);
        appendTranscript("\"outputTranscription\"", res.said);
        // Tono de la voz segun lo que dice (cuentos tranquilos, preguntas curiosas)
        if (res.said.indexOf("abía una vez") >= 0 || res.said.indexOf("uenas noches") >= 0) face::setSpeakingMood(face::Mood::CALM);
        const bool complete = strstr(ws.msg, "\"turnComplete\"") != nullptr;   // antes de decodificar (deja ceros)
        if (strstr(ws.msg, "\"inlineData\"")) handleAudio(started, t0);
        if (complete) { res.ok = true; break; }
    }
    if (started) audio::streamEnd();
    res.totalMs = millis() - t0;
    lastUseMs = millis();
    if (!res.ok) ws.close();
    Serial.printf("[IA] oyo: \"%s\"\n[IA] dijo: \"%s\"\n[IA] primera voz %lu ms, total %lu ms%s%s\n", res.heard.c_str(),
                  res.said.c_str(), (unsigned long)res.firstAudioMs, (unsigned long)res.totalMs,
                  res.error.length() ? " | error: " : "", res.error.c_str());
}

void aiTask(void*) {
    Job j;
    for (;;) {
        if (xQueueReceive(jobs, &j, pdMS_TO_TICKS(1000)) != pdPASS) {
            if (ws.isOpen() && millis() - lastUseMs > SESSION_IDLE_MS) { ws.close(); Serial.println(F("[IA] sesion cerrada (inactiva)")); }
            continue;
        }
        if (j.type == JobType::CLOSE) { ws.close(); continue; }
        if (j.type == JobType::PREPARE) { if (ai::available()) openSession(); continue; }
        res = ai::Result();
        if (!ai::available()) res.error = "sin_red";
        else doAsk();
        if (closeAfterTurn) { ws.close(); closeAfterTurn = false; }
        aWaitAudio = false;
        aBusy = false;
        aDone = true;
    }
}

}  // namespace

namespace ai {

bool begin() {
    ws.msg = (char*)heap_caps_malloc(MSG_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    inBuf  = (int16_t*)heap_caps_malloc(IN_CAP * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    outBuf = (int16_t*)heap_caps_malloc(MSG_CAP / 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    work   = (float*)heap_caps_malloc(MSG_CAP * 2 + 256, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    frameBuf = (char*)heap_caps_malloc(FRAME_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    jobs   = xQueueCreate(4, sizeof(Job));
    if (!ws.msg || !inBuf || !outBuf || !work || !frameBuf || !jobs) { Serial.println(F("[IA] ERROR: sin memoria PSRAM")); return false; }
    return xTaskCreatePinnedToCore(aiTask, "ai", 16384, nullptr, 3, nullptr, 0) == pdPASS;
}

bool available() { return net::connected() && net::timeValid() && net::apiKey()[0]; }

void prepare() {
    if (!jobs || !available()) return;
    Job j{JobType::PREPARE};
    xQueueSend(jobs, &j, 0);
}

bool ask(const int16_t* pcm, size_t n) {
    if (!jobs || aBusy) return false;
    inN = n > IN_CAP ? IN_CAP : n;
    memcpy(inBuf, pcm, inN * 2);
    aBusy = true; aDone = false; aWaitAudio = true;
    Job j{JobType::ASK};
    if (xQueueSend(jobs, &j, 0) != pdPASS) { aBusy = false; return false; }
    return true;
}

bool busy()              { return aBusy.load(); }
bool done()              { return aDone.exchange(false); }
bool waitingFirstAudio() { return aWaitAudio.load(); }
const Result& result()   { return res; }

void endSession() {
    if (!jobs) return;
    Job j{JobType::CLOSE};
    xQueueSend(jobs, &j, 0);
}

}  // namespace ai
