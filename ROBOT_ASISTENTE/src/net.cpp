#include "net.h"

#include <atomic>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#include "config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef JIVO_SERVER_URL
#define JIVO_SERVER_URL ""
#endif
#ifndef JIVO_DEVICE_TOKEN
#define JIVO_DEVICE_TOKEN ""
#endif
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASS
#define WIFI_PASS ""
#endif

namespace {

String ssid, pass, server, token;
std::atomic<bool> aConnected{false}, aPortal{false}, aPortalReq{false}, aTimeSet{false};
std::atomic<int>  aRssi{0};

DNSServer* dns = nullptr;
WebServer* web = nullptr;

void loadCreds() {
    Preferences p;
    p.begin("jivo", false);
    if (p.isKey("key")) p.remove("key");   // borra la antigua clave de IA: ya no se guarda en el robot
    ssid   = p.getString("ssid", "");
    pass   = p.getString("pass", "");
    server = p.getString("srv", "");
    token  = p.getString("tok", "");
    p.end();
    if (ssid.isEmpty())   { ssid = WIFI_SSID; pass = WIFI_PASS; }
    if (server.isEmpty()) server = JIVO_SERVER_URL;
    if (token.isEmpty())  token  = JIVO_DEVICE_TOKEN;
}

String htmlEscape(const String& s) {
    String o; o.reserve(s.length() + 8);
    for (char c : s) {
        if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;";
        else if (c == '"') o += "&quot;"; else if (c == '\'') o += "&#39;"; else o += c;
    }
    return o;
}

// ---------------------------------------------------------------------------
// Portal de configuracion (pagina sencilla, apta para movil)
// ---------------------------------------------------------------------------
void handleRoot() {
    // Lista de redes como sugerencias: si el escaneo falla (n < 0), se escribe el nombre a mano.
    int n = WiFi.scanNetworks();
    String opts;
    for (int i = 0; i < n; ++i) {
        String s = WiFi.SSID(i);
        if (s.isEmpty() || opts.indexOf("value=\"" + htmlEscape(s) + "\"") >= 0) continue;
        opts += "<option value=\"" + htmlEscape(s) + "\">" + String(WiFi.RSSI(i)) + " dBm</option>";
    }
    Serial.printf("[NET] portal: %d redes encontradas\n", n < 0 ? 0 : n);
    String page =
        "<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Jivo</title><style>body{font-family:sans-serif;background:#0b1220;color:#e8f6ff;margin:0;padding:20px}"
        "h1{color:#20e0ff}label{display:block;margin-top:14px}input,select{width:100%;padding:10px;font-size:16px;"
        "border-radius:8px;border:1px solid #2a3a55;background:#111a2e;color:#fff;box-sizing:border-box}"
        "button{margin-top:20px;width:100%;padding:12px;font-size:17px;border:0;border-radius:10px;background:#20e0ff;color:#002}"
        "small{color:#8aa}</style></head><body><h1>Hola, soy Jivo</h1><p>Configura mi conexion:</p>"
        "<form method='POST' action='/save'><label>Red WiFi (2.4 GHz): elige o escribe el nombre</label>"
        "<input name='ssid' list='redes' autocomplete='off' autocapitalize='none' value='" + htmlEscape(ssid) +
        "'><datalist id='redes'>" + opts + "</datalist><label>Contrasena del WiFi</label><input name='pass' type='password' placeholder='(sin cambios)'>"
        "<label>Servidor de Jivo</label><input name='srv' placeholder='wss://... o ws://IP:8080/robot' value='" +
        htmlEscape(server) + "'><label>Token del robot</label><input name='tok' type='password' placeholder='" +
        String(token.isEmpty() ? "pega aqui el token" : "(ya hay uno guardado)") + "'>"
        "<button>Guardar y reiniciar</button></form><p><small>Los datos se guardan solo en el robot.</small></p></body></html>";
    web->send(200, "text/html; charset=utf-8", page);
}

void handleSave() {
    Preferences p;
    p.begin("jivo", false);
    if (web->hasArg("ssid") && web->arg("ssid").length()) p.putString("ssid", web->arg("ssid"));
    if (web->hasArg("pass") && web->arg("pass").length()) p.putString("pass", web->arg("pass"));
    if (web->hasArg("srv")  && web->arg("srv").length())  p.putString("srv",  web->arg("srv"));
    if (web->hasArg("tok")  && web->arg("tok").length())  p.putString("tok",  web->arg("tok"));
    p.end();
    web->send(200, "text/html; charset=utf-8",
              "<!doctype html><meta charset='utf-8'><meta name='viewport' content='width=device-width'>"
              "<body style='font-family:sans-serif;background:#0b1220;color:#e8f6ff;padding:20px'>"
              "<h2>¡Gracias! Me reinicio y me conecto...</h2></body>");
    delay(1500);   // dejar que salga la respuesta antes de reiniciar (solo aqui)
    ESP.restart();
}

void startPortalNow() {
    if (aPortal) return;
    Serial.println(F("[NET] Portal de configuracion: conectate a la red WiFi \"Jivo-Config\" y abre http://192.168.4.1"));
    WiFi.mode(WIFI_AP_STA);
    WiFi.disconnect();   // deja de intentar el WiFi anterior: si no, el escaneo de redes falla
    WiFi.softAP("Jivo-Config");
    dns = new DNSServer();
    dns->start(53, "*", WiFi.softAPIP());
    web = new WebServer(80);
    web->on("/", handleRoot);
    web->on("/save", HTTP_POST, handleSave);
    web->onNotFound(handleRoot);   // portal cautivo: cualquier URL lleva a la pagina
    web->begin();
    aPortal = true;
}

void timeSynced(struct timeval*) {
    if (!aTimeSet) Serial.printf("[NET] Hora sincronizada: %s\n", net::localTimeText().c_str());
    aTimeSet = true;
}

void netTask(void*) {
    uint32_t lastTry = 0;
    bool     sntpStarted = false;
    bool     wasConnected = false;

    if (ssid.isEmpty()) startPortalNow();
    else { WiFi.mode(WIFI_STA); WiFi.setSleep(false); }   // sin ahorro: respuestas de la IA mas rapidas

    for (;;) {
        if (aPortalReq.exchange(false)) startPortalNow();
        if (aPortal) { dns->processNextRequest(); web->handleClient(); }

        const bool up = WiFi.status() == WL_CONNECTED;
        if (up != wasConnected) {
            wasConnected = up;
            aConnected = up;
            if (up) Serial.printf("[NET] WiFi conectado a \"%s\" (%s, %d dBm)\n", ssid.c_str(),
                                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
            else    Serial.println(F("[NET] WiFi desconectado"));
        }
        if (up) {
            aRssi = WiFi.RSSI();
            if (!sntpStarted) {
                sntpStarted = true;
                sntp_set_time_sync_notification_cb(timeSynced);
                configTzTime(JIVO_TZ, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
            }
        } else if (!aPortal && !ssid.isEmpty() && millis() - lastTry > 15000) {   // con el portal abierto no se reintenta
            lastTry = millis();
            Serial.printf("[NET] conectando a \"%s\"...\n", ssid.c_str());
            WiFi.begin(ssid.c_str(), pass.c_str());
        }
        vTaskDelay(pdMS_TO_TICKS(aPortal ? 5 : 250));
    }
}

}  // namespace

namespace net {

bool begin() {
    loadCreds();
    Serial.printf("[NET] WiFi: %s | servidor: %s | token: %s\n", ssid.isEmpty() ? "(sin configurar)" : ssid.c_str(),
                  server.isEmpty() ? "(sin configurar)" : server.c_str(), token.isEmpty() ? "NO" : "si");
    return xTaskCreatePinnedToCore(netTask, "net", 6144, nullptr, 1, nullptr, 0) == pdPASS;
}

bool connected()    { return aConnected.load(); }
bool timeValid()    { return aTimeSet.load(); }
bool portalActive() { return aPortal.load(); }
int  rssi()         { return aRssi.load(); }
const char* serverUrl()   { return server.c_str(); }
const char* deviceToken() { return token.c_str(); }
void startPortal()  { aPortalReq = true; }

String localTimeText() {
    static const char* DIAS[]  = {"domingo", "lunes", "martes", "miercoles", "jueves", "viernes", "sabado"};
    static const char* MESES[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto",
                                  "septiembre", "octubre", "noviembre", "diciembre"};
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_year < 120) return "hora desconocida";
    char buf[80];
    snprintf(buf, sizeof(buf), "%s %d de %s de %d, %02d:%02d", DIAS[t.tm_wday], t.tm_mday, MESES[t.tm_mon],
             t.tm_year + 1900, t.tm_hour, t.tm_min);
    return buf;
}

}  // namespace net
