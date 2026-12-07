#include "ai.h"

#include <ArduinoJson.h>
#include <NetworkClient.h>
#include <NetworkClientSecure.h>
#include <atomic>
#include <esp_heap_caps.h>

#include "alarms.h"
#include "audio.h"
#include "config.h"
#include "face.h"
#include "mic.h"
#include "net.h"

// La IA vive en el servidor de JIVO (carpeta servidor/), que guarda la clave de
// OpenAI. El robot solo conoce la URL del servidor y su token. Protocolo: ver
// servidor/src/relay.js. La voz viaja como PCM 16 kHz binario en ambos sentidos.

namespace {

constexpr size_t   MSG_CAP   = 128 * 1024;        // mensaje WebSocket mas grande (PSRAM)
constexpr size_t   IN_CAP    = 16000 * MIC_RECORD_SECONDS;   // frase de entrada (modo sin directo)
constexpr size_t   CHUNK     = 1600;              // 100 ms de voz por trama
constexpr uint32_t SESSION_IDLE_MS = AI_HISTORY_RESET_MS;   // la sesion (y su memoria) dura esto sin hablar
constexpr uint32_t LIMIT_BACKOFF_MS = 60000;      // sin saldo / limite de OpenAI: no reintentar en 1 min

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------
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

// ws://host:puerto/ruta o wss://host/ruta
struct Url { bool tls = false; String host; uint16_t port = 0; String path; };

bool parseUrl(const String& u, Url& o) {
    int p;
    if (u.startsWith("wss://"))     { o.tls = true;  o.port = 443; p = 6; }
    else if (u.startsWith("ws://")) { o.tls = false; o.port = 80;  p = 5; }
    else return false;
    const int slash = u.indexOf('/', p);
    const String hp = slash < 0 ? u.substring(p) : u.substring(p, slash);
    o.path = slash < 0 ? String("/") : u.substring(slash);
    const int colon = hp.lastIndexOf(':');
    if (colon > 0) { o.port = (uint16_t)hp.substring(colon + 1).toInt(); o.host = hp.substring(0, colon); }
    else o.host = hp;
    return o.host.length() && o.port;
}

// ---------------------------------------------------------------------------
// WebSocket cliente minimo (ws:// en la red de casa, wss:// en internet)
// ---------------------------------------------------------------------------
class Ws {
public:
    char*   msg = nullptr;    // ultimo mensaje recibido (PSRAM)
    size_t  len = 0;
    uint8_t op  = 0;          // 0x1 texto, 0x2 binario

    bool open() {
        close();
        Url u;
        if (!parseUrl(net::serverUrl(), u)) { Serial.println(F("[IA] URL del servidor no valida (ws://... o wss://...)")); return false; }
        if (u.tls) { tls_.useBuiltinCACertBundle(); tls_.setTimeout(15); cli_ = &tls_; }
        else       { plain_.setTimeout(15); cli_ = &plain_; }
        if (!cli_->connect(u.host.c_str(), u.port)) {
            Serial.printf("[IA] no se pudo conectar con %s:%u%s | RAM interna libre %u KB\n", u.host.c_str(), u.port,
                          u.tls ? " (TLS)" : "", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
            return false;
        }
        cli_->setNoDelay(true);   // sin Nagle: cada trama de voz sale ya (si no, esperas de ~200 ms)
        uint8_t k[16]; for (auto& b : k) b = (uint8_t)esp_random();
        char kb[32]; kb[b64Encode(k, 16, kb)] = 0;
        String req = String("GET ") + u.path + " HTTP/1.1\r\nHost: " + u.host +
                     "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " +
                     kb + "\r\nAuthorization: Bearer " + net::deviceToken() + "\r\n\r\n";
        if (!writeAll((const uint8_t*)req.c_str(), req.length())) { close(); return false; }
        String line;
        if (!readLine(line, 8000)) { Serial.println(F("[IA] el servidor no respondio al saludo")); close(); return false; }
        const bool ok = line.indexOf(" 101") > 0;
        if (!ok) Serial.printf("[IA] servidor rechazo la conexion: %s%s\n", line.c_str(),
                               line.indexOf(" 401") > 0 ? " (token del robot no valido)" : "");
        while (readLine(line, 3000) && line.length()) {}
        if (!ok) { close(); return false; }
        open_ = true;
        return true;
    }
    bool isOpen() { return open_ && cli_ && cli_->connected(); }
    void close() {
        if (open_) sendFrame(0x8, nullptr, 0);
        if (cli_) cli_->stop();
        open_ = false;
    }

    bool sendText(const String& s) { return sendFrame(0x1, (const uint8_t*)s.c_str(), s.length()); }
    bool sendBinary(const uint8_t* d, size_t n) { return sendFrame(0x2, d, n); }

    // Recibe un mensaje completo. 1 = mensaje en msg/len/op, 0 = nada en timeoutMs, -1 = cerrado/error.
    int recv(uint32_t timeoutMs) {
        len = 0; op = 0;
        const uint32_t t0 = millis();
        for (;;) {
            while (!cli_->available()) {
                if (!cli_->connected()) { open_ = false; return -1; }
                if (len == 0 && millis() - t0 >= timeoutMs) return 0;
                if (len && millis() - t0 > 15000) return -1;
                vTaskDelay(pdMS_TO_TICKS(2));
            }
            uint8_t h[2];
            if (!readExact(h, 2)) return -1;
            const bool fin = h[0] & 0x80; const uint8_t fop = h[0] & 0x0F;
            uint64_t n = h[1] & 0x7F;
            if (n == 126) { uint8_t e[2]; if (!readExact(e, 2)) return -1; n = (e[0] << 8) | e[1]; }
            else if (n == 127) { uint8_t e[8]; if (!readExact(e, 8)) return -1; n = 0; for (int i = 0; i < 8; ++i) n = (n << 8) | e[i]; }
            if (h[1] & 0x80) { uint8_t m[4]; if (!readExact(m, 4)) return -1; }   // el servidor no deberia enmascarar
            if (fop == 0x8) { open_ = false; cli_->stop(); return -1; }
            if (fop == 0x9 || fop == 0xA) {                        // ping / pong
                uint8_t p[125]; const size_t pn = n > 125 ? 125 : (size_t)n;
                if (!readExact(p, pn)) return -1;
                if (fop == 0x9) sendFrame(0xA, p, pn);
                continue;
            }
            if (fop) op = fop;                                     // 0 = continuacion
            const size_t room = len + n + 1 < MSG_CAP ? (size_t)n : (MSG_CAP - 1 - len);
            if (!readExact((uint8_t*)msg + len, room)) return -1;
            len += room;
            for (uint64_t skip = n - room; skip; ) { uint8_t t[256]; size_t s = skip > 256 ? 256 : (size_t)skip; if (!readExact(t, s)) return -1; skip -= s; }
            if (fin) { msg[len] = 0; return 1; }
        }
    }

private:
    NetworkClient       plain_;
    NetworkClientSecure tls_;
    NetworkClient*      cli_ = nullptr;
    bool open_ = false;

    bool writeAll(const uint8_t* p, size_t n) {
        while (n) { size_t w = cli_->write(p, n > 2048 ? 2048 : n); if (!w) return false; p += w; n -= w; }
        return true;
    }
    bool sendFrame(uint8_t fop, const uint8_t* d, size_t n) {
        if (!cli_) return false;
        uint8_t h[14]; size_t hl = 0;
        h[hl++] = 0x80 | fop;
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
            if (!cli_->available()) {
                if (!cli_->connected() || millis() - t0 > 10000) return false;
                vTaskDelay(pdMS_TO_TICKS(1));
                continue;
            }
            const int r = cli_->read(p, n);
            if (r > 0) { p += r; n -= r; }
        }
        return true;
    }
    bool readLine(String& out, uint32_t timeoutMs) {
        out = ""; const uint32_t t0 = millis();
        for (;;) {
            if (!cli_->available()) {
                if (!cli_->connected() || millis() - t0 > timeoutMs) return false;
                vTaskDelay(pdMS_TO_TICKS(2)); continue;
            }
            const int c = cli_->read();
            if (c == '\n') { if (out.endsWith("\r")) out.remove(out.length() - 1); return true; }
            if (c >= 0 && out.length() < 400) out += (char)c;
        }
    }
};

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------
enum class JobType : uint8_t { PREPARE, ASK, STREAM, CUT, CLOSE, MUSIC };
struct Job { JobType type; };

QueueHandle_t     jobs = nullptr;
std::atomic<bool> aBusy{false}, aDone{false}, aWaitAudio{false};
std::atomic<bool> aStreaming{false}, aEnd{false}, aCancel{false}, aInterrupt{false};
std::atomic<uint32_t> aPlayedMs{0};   // lo que sono de la respuesta al interrumpir
uint32_t          streamPos = 0;      // posicion del microfono desde la que se envia
char              musicId[40] = "";   // audio pedido con playMusic()
ai::Result        res;
Ws                ws;
int16_t*          inBuf  = nullptr;   // frase de entrada (PSRAM)
size_t            inN    = 0;
uint32_t          lastUseMs = 0;
String            openError;          // por que no se pudo abrir la sesion
uint32_t          limitUntil = 0;     // sin reintentos hasta aqui (millis) tras "limite"
std::atomic<bool> aReachable{true};  // el ultimo intento con el servidor funciono (indicador en pantalla)

bool openSessionRaw() {
    if (ws.isOpen()) return true;
    if (limitUntil && (int32_t)(millis() - limitUntil) < 0) { openError = "limite"; return false; }
    limitUntil = 0;
    openError = "conexion";
    const uint32_t t0 = millis();
    if (!ws.open()) return false;
    JsonDocument hello;
    hello["type"]   = "hello";
    hello["time"]   = net::localTimeText();
    hello["alarms"] = alarms::describe();
    String s; serializeJson(hello, s);
    if (!ws.sendText(s)) { ws.close(); return false; }
    for (;;) {
        const int r = ws.recv(10000);
        if (r <= 0) { Serial.println(F("[IA] el servidor no abrio la sesion a tiempo")); ws.close(); return false; }
        if (ws.op != 0x1) continue;
        JsonDocument d;
        if (deserializeJson(d, ws.msg, ws.len)) continue;
        const char* type = d["type"] | "";
        if (!strcmp(type, "ready")) break;
        if (!strcmp(type, "error")) {
            openError = (const char*)(d["code"] | "servidor");
            if (openError == "limite") limitUntil = millis() + LIMIT_BACKOFF_MS;
            Serial.printf("[IA] el servidor no pudo abrir la sesion: %s%s\n", openError.c_str(),
                          openError == "limite" ? " (sin saldo o limite de OpenAI: reintento en 1 min)" : "");
            ws.close();
            return false;
        }
    }
    lastUseMs = millis();
    Serial.printf("[IA] sesion lista en %lu ms\n", (unsigned long)(millis() - t0));
    return true;
}

bool openSession() {
    const bool ok = openSessionRaw();
    aReachable = ok;
    return ok;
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
    if (!strcmp(name, "reproducir_audio")) {
        res.music = (const char*)(args["id"] | "");
        return "El audio sonara justo cuando termines tu frase: presentalo en una frase muy corta.";
    }
    if (!strcmp(name, "celebrar")) {
        res.celebrate = true;
        face::setSpeakingMood(face::Mood::EXCITED);   // ya mientras lo felicita
        return "Felicitalo con una frase corta y muy alegre.";
    }
    if (!strcmp(name, "dormir")) { res.sleep = true; return "Despidete con una frase corta y tierna."; }
    if (!strcmp(name, "parar"))  { res.stop = true;  return "No digas nada mas."; }
    return "Funcion desconocida.";
}

// Mensaje de texto del servidor durante una respuesta. true = la respuesta termino.
bool handleText(bool& started) {
    JsonDocument d;
    if (deserializeJson(d, ws.msg, ws.len)) return false;
    const char* type = d["type"] | "";
    if (!strcmp(type, "heard")) { res.heard = (const char*)(d["text"] | ""); return false; }
    if (!strcmp(type, "said")) {
        res.said = (const char*)(d["text"] | "");
        // Tono de la voz segun lo que dice (cuentos tranquilos)
        if (res.said.indexOf("abía una vez") >= 0 || res.said.indexOf("uenas noches") >= 0) face::setSpeakingMood(face::Mood::CALM);
        return false;
    }
    if (!strcmp(type, "tool")) {
        const char* name = d["name"] | "";
        const String r = runTool(name, d["args"].as<JsonObjectConst>());
        Serial.printf("[IA] funcion %s -> %s\n", name, r.c_str());
        JsonDocument o;
        o["type"] = "tool_result"; o["id"] = d["id"]; o["result"] = r;
        String s; serializeJson(o, s);
        ws.sendText(s);
        return false;
    }
    if (!strcmp(type, "stop")) {   // el servidor bloqueo la respuesta (moderacion)
        Serial.println(F("[IA] respuesta cortada por el servidor"));
        if (started) audio::streamAbort();
        started = false;
        res.stop = true;
        return false;
    }
    if (!strcmp(type, "error")) {
        res.error = (const char*)(d["code"] | "servidor");
        return true;
    }
    if (!strcmp(type, "done")) {
        res.ok = !strcmp(d["status"] | "", "completed") || res.stop;
        return true;
    }
    return false;
}

// Avisa al servidor de la interrupcion y de cuanto alcanzo a sonar.
void sendCancel(uint32_t playedMs) {
    char b[64];
    snprintf(b, sizeof(b), "{\"type\":\"cancel\",\"played_ms\":%lu}", (unsigned long)playedMs);
    ws.sendText(b);
}

// Recibe la respuesta (voz, textos, funciones) hasta "done" o un error.
void receiveResponse(uint32_t t0) {
    bool started = false;
    face::setSpeakingMood(face::Mood::HAPPY);
    uint32_t lastMsg = millis();
    for (;;) {
        if (aInterrupt.exchange(false) && !res.interrupted) {
            res.interrupted = true;
            const uint32_t played = started ? aPlayedMs.load() : 0;
            started = false;
            sendCancel(played);
            Serial.printf("[IA] interrumpida tras %lu ms de voz\n", (unsigned long)played);
            lastMsg = millis();
        }
        // Tras interrumpir solo se espera el "done" (2 s como mucho) para dejar la sesion limpia
        const uint32_t limit = res.interrupted ? 2000 : 20000;
        const int r = ws.recv(100);
        if (r == 0) {
            if (millis() - lastMsg < limit) continue;
            if (!res.interrupted) res.error = "tiempo"; else ws.close();
            break;
        }
        if (r < 0)  { res.error = "conexion_cerrada"; break; }
        lastMsg = millis();
        if (ws.op == 0x2) {                     // voz de Jivo, ya a 16 kHz
            if (ws.len < 2 || res.stop || res.interrupted) continue;
            if (!started) {
                started = true;
                res.audio = true;
                res.firstAudioMs = millis() - t0;
                aWaitAudio = false;
                audio::streamBegin();
            }
            audio::streamWrite((const int16_t*)ws.msg, ws.len / 2);
        } else if (handleText(started)) {
            break;
        }
    }
    if (started) audio::streamEnd();
    res.totalMs = millis() - t0;
    lastUseMs = millis();
    // Tras un error la sesion puede quedar a medias: la siguiente empieza limpia.
    if (res.error == "limite") limitUntil = millis() + LIMIT_BACKOFF_MS;
    aReachable = res.error != "limite" && !res.error.startsWith("conexion");
    if (res.error.length() && res.error != "vacio") ws.close();
    Serial.printf("[IA] oyo: \"%s\"\n[IA] dijo: \"%s\"\n[IA] primera voz %lu ms, total %lu ms%s%s\n", res.heard.c_str(),
                  res.said.c_str(), (unsigned long)res.firstAudioMs, (unsigned long)res.totalMs,
                  res.error.length() ? " | error: " : "", res.error.c_str());
}

// Una sesion reutilizada puede estar muerta sin saberlo (corte de WiFi, servidor
// reiniciado): el envio "funciona" y el fallo aparece al leer. Si pasa antes de
// recibir respuesta, se reabre la sesion y se reenvia la frase entera (sigue
// guardada en el microfono o en inBuf). Una sola vez.
bool shouldRetry(bool suspect, bool& retried) {
    if (!suspect || retried || res.audio || res.interrupted) return false;
    if (res.error != "envio" && res.error != "conexion_cerrada") return false;
    retried = true;
    Serial.println(F("[IA] la conexion estaba caida: reabro la sesion y reenvio la frase"));
    ws.close();
    res = ai::Result();
    return true;
}

// Frase ya grabada (tecla q, o "Jivo" reconocido al final de la frase)
void doAsk() {
    const uint32_t t0 = millis();
    bool retried = false;
    do {
        const bool reused = ws.isOpen();
        if (!openSession()) { res.error = openError; return; }
        while (ws.recv(0) == 1) {}   // descarta restos de un turno anterior
        bool ok = true;
        for (size_t i = 0; ok && i < inN; i += CHUNK)
            ok = ws.sendBinary((const uint8_t*)(inBuf + i), (inN - i < CHUNK ? inN - i : CHUNK) * 2);
        ok = ok && ws.sendText("{\"type\":\"end\"}");
        if (ok) receiveResponse(t0);
        else { ws.close(); res.error = "envio"; }
        if (!shouldRetry(reused, retried)) return;
    } while (true);
}

// Voz en directo: envia el microfono cada 50 ms mientras el nino habla.
void doStream() {
    const uint32_t t0 = millis();
    const bool reused = ws.isOpen();
    if (!openSession()) { res.error = openError; return; }
    while (ws.recv(0) == 1) {}   // descarta restos de un turno anterior
    uint32_t pos    = streamPos;
    size_t   sent   = 0;
    bool     broken = false;      // fallo el envio: se reenviara todo al terminar la frase
    for (;;) {
        if (aCancel) {
            if (!broken) ws.sendText("{\"type\":\"cancel\"}");
            Serial.printf("[IA] envio en directo descartado (%.1f s enviados)\n", sent / 16000.f);
            res.error = "cancelado";
            return;
        }
        const bool ending = aEnd.load();
        const uint32_t limit = mic::lastPhraseEnd();   // valido cuando ending
        for (;;) {
            size_t want = CHUNK;
            if (ending) {
                if ((int32_t)(limit - pos) <= 0) break;
                if (limit - pos < want) want = limit - pos;
            }
            const size_t n = mic::read(pos, inBuf, want);
            if (!n) break;
            if (broken) continue;
            if (ws.sendBinary((const uint8_t*)inBuf, n * 2)) sent += n;
            else { broken = true; ws.close(); }
        }
        if (ending) break;
        if (millis() - t0 > MIC_MAX_UTTER_MS + 5000) {   // nunca llego el fin de frase
            if (!broken) ws.sendText("{\"type\":\"cancel\"}");
            res.error = "tiempo";
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    aStreaming = false;
    const uint32_t phraseEnd = mic::lastPhraseEnd();
    const uint32_t tEnd = millis();
    if (!broken && ws.sendText("{\"type\":\"end\"}")) {
        Serial.printf("[IA] frase enviada en directo: %.1f s\n", sent / 16000.f);
        receiveResponse(tEnd);   // los tiempos se miden desde el fin de la frase
    } else {
        ws.close(); res.error = "envio";
    }
    bool retried = false;
    while (shouldRetry(reused || broken, retried)) {   // reenvio completo desde el microfono
        if (!openSession()) { res.error = openError; return; }
        uint32_t p = streamPos;
        bool ok = true;
        while (ok && (int32_t)(phraseEnd - p) > 0) {
            const size_t want = phraseEnd - p < CHUNK ? phraseEnd - p : CHUNK;
            const size_t n = mic::read(p, inBuf, want);
            if (!n) break;
            ok = ws.sendBinary((const uint8_t*)inBuf, n * 2);
        }
        ok = ok && ws.sendText("{\"type\":\"end\"}");
        if (ok) receiveResponse(tEnd);
        else { ws.close(); res.error = "envio"; }
    }
}

// Audio de la biblioteca: se pide al servidor y suena mientras llega.
void musicOnce() {
    if (!openSession()) { res.error = openError; return; }
    while (ws.recv(0) == 1) {}
    char req[80];
    snprintf(req, sizeof(req), "{\"type\":\"music\",\"id\":\"%s\"}", musicId);
    if (!ws.sendText(req)) { ws.close(); res.error = "envio"; return; }
    bool started = false, cancelled = false;
    uint32_t lastMsg = millis();
    for (;;) {
        if (aInterrupt.exchange(false) && !cancelled) {   // cortar la musica (tecla, palmada...)
            cancelled = true;
            ws.sendText("{\"type\":\"cancel\"}");
            if (started) audio::streamAbort();
            started = false;
        }
        const int r = ws.recv(100);
        if (r < 0) { res.error = "conexion_cerrada"; break; }
        if (r == 0) { if (millis() - lastMsg > (cancelled ? 2000u : 10000u)) { res.error = "tiempo"; break; } continue; }
        lastMsg = millis();
        if (ws.op == 0x2) {
            if (cancelled || ws.len < 2) continue;
            if (!started) { started = true; res.audio = true; audio::streamBegin(); }
            audio::streamWrite((const int16_t*)ws.msg, ws.len / 2);
            continue;
        }
        JsonDocument d;
        if (deserializeJson(d, ws.msg, ws.len)) continue;
        const char* type = d["type"] | "";
        if (!strcmp(type, "music_start")) {
            const char* f = d["face"] | "HAPPY";
            for (uint8_t i = 0; i < EXPRESSION_COUNT; ++i)
                if (!strcmp(expressionName((Expression)i), f)) face::setExpression((Expression)i);
            Serial.printf("[IA] audio %s (%.1f s)\n", musicId, (d["ms"] | 0) / 1000.f);
        } else if (!strcmp(type, "music_end")) {
            const char* status = d["status"] | "";
            res.ok = !strcmp(status, "completed");
            if (strcmp(status, "completed") && strcmp(status, "cancelled")) res.error = status;
            break;
        } else if (!strcmp(type, "error")) {
            res.error = (const char*)(d["code"] | "servidor");
            break;
        }
    }
    if (started) audio::streamEnd();
    lastUseMs = millis();
    if (res.error.length()) ws.close();
}

// Pide un audio. Si la sesion reutilizada estaba caida, la reabre y lo pide otra vez.
void doMusic() {
    bool retried = false;
    for (;;) {
        const bool reused = ws.isOpen();
        musicOnce();
        if (!shouldRetry(reused, retried)) break;
    }
    if (res.error.length()) Serial.printf("[IA] el audio %s no se pudo reproducir: %s\n", musicId, res.error.c_str());
}

void aiTask(void*) {
    Job j;
    for (;;) {
        if (xQueueReceive(jobs, &j, pdMS_TO_TICKS(1000)) != pdPASS) {
            if (ws.isOpen() && millis() - lastUseMs > SESSION_IDLE_MS) { ws.close(); Serial.println(F("[IA] sesion cerrada (inactiva)")); }
            // Sin WiFi el socket queda muerto aunque parezca abierto: se cierra ya
            // (el servidor recuerda lo hablado y la siguiente sesion lo retoma)
            if (ws.isOpen() && !net::connected()) { ws.close(); Serial.println(F("[IA] sesion cerrada (se perdio el WiFi)")); }
            continue;
        }
        if (j.type == JobType::CLOSE) { ws.close(); continue; }
        if (j.type == JobType::CUT) {   // la respuesta ya habia llegado entera, pero seguia sonando
            if (ws.isOpen()) { sendCancel(aPlayedMs); Serial.printf("[IA] interrumpida tras %lu ms de voz\n", (unsigned long)aPlayedMs.load()); }
            continue;
        }
        if (j.type == JobType::PREPARE) { if (ai::available()) openSession(); continue; }
        res = ai::Result();
        aInterrupt = false;
        if (!ai::available()) res.error = "sin_red";
        else if (j.type == JobType::STREAM) doStream();
        else if (j.type == JobType::MUSIC) doMusic();
        else doAsk();
        aStreaming = false;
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
    jobs   = xQueueCreate(4, sizeof(Job));
    if (!ws.msg || !inBuf || !jobs) { Serial.println(F("[IA] ERROR: sin memoria PSRAM")); return false; }
    return xTaskCreatePinnedToCore(aiTask, "ai", 16384, nullptr, 3, nullptr, 0) == pdPASS;
}

bool available() { return net::connected() && net::timeValid() && net::serverUrl()[0] && net::deviceToken()[0]; }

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

bool playMusic(const char* id) {
    if (!jobs || aBusy || !id || !id[0]) return false;
    strncpy(musicId, id, sizeof(musicId) - 1);
    musicId[sizeof(musicId) - 1] = 0;
    aBusy = true; aDone = false; aWaitAudio = false;
    Job j{JobType::MUSIC};
    if (xQueueSend(jobs, &j, 0) != pdPASS) { aBusy = false; return false; }
    return true;
}

bool streamStart(uint32_t micPos) {
    if (!jobs || aBusy) return false;
    streamPos = micPos;
    aEnd = false; aCancel = false; aStreaming = true;
    aBusy = true; aDone = false; aWaitAudio = true;
    Job j{JobType::STREAM};
    if (xQueueSend(jobs, &j, 0) != pdPASS) { aBusy = false; aStreaming = false; return false; }
    return true;
}
void interrupt() {
    aPlayedMs = audio::streamPlayedMs();
    audio::streamAbort();
    if (aBusy) { aInterrupt = true; return; }
    Job j{JobType::CUT};
    if (jobs) xQueueSend(jobs, &j, 0);
}
void streamEnd()    { aEnd = true; }
void streamCancel() { aCancel = true; }
bool streaming()    { return aStreaming.load(); }

bool reachable()         { return aReachable.load(); }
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
