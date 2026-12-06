// Actualizacion por WiFi con vuelta atras automatica (ver ota.h).
#include "ota.h"

#include <ArduinoOTA.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <atomic>

#include "audio.h"
#include "conversation.h"
#include "face.h"
#include "net.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef JIVO_OTA_PASSWORD
#define JIVO_OTA_PASSWORD ""
#endif

// El core de Arduino marca el firmware como bueno nada mas arrancar salvo que
// esta funcion devuelva true: asi lo marcamos nosotros tras 60 s sin fallos.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

constexpr uint32_t HEALTHY_MS = 60000;
bool              started = false, validated = false;
std::atomic<bool> busy{false};
int               lastPct = -1;

const char* resetReason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:  return "encendido";
        case ESP_RST_SW:       return "reinicio pedido";
        case ESP_RST_PANIC:    return "FALLO (panic)";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:      return "FALLO (watchdog: algo se colgo)";
        case ESP_RST_BROWNOUT: return "BAJADA DE TENSION (revisa la alimentacion)";
        case ESP_RST_DEEPSLEEP: return "despertar";
        default:               return "otro";
    }
}

void startOta() {
    ArduinoOTA.setHostname("jivo");
    ArduinoOTA.setPassword(JIVO_OTA_PASSWORD);
    ArduinoOTA.setRebootOnSuccess(true);
    ArduinoOTA.onStart([] {
        busy = true; lastPct = -1;
        conversation::cancel();
        audio::stop();
        setExpression(THINKING);
        Serial.println(F("[OTA] recibiendo firmware nuevo..."));
    });
    ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
        const int pct = total ? (int)(done * 100ULL / total) : 0;
        if (pct / 10 != lastPct / 10) Serial.printf("[OTA] %d %%\n", pct);
        lastPct = pct;
    });
    ArduinoOTA.onEnd([] { Serial.println(F("[OTA] listo: reiniciando con el firmware nuevo (a prueba 60 s)")); });
    ArduinoOTA.onError([](ota_error_t e) {
        busy = false;
        Serial.printf("[OTA] ERROR %u: no se cambio nada, sigue el firmware actual\n", (unsigned)e);
        setExpression(ERROR);
    });
    ArduinoOTA.begin();
    Serial.printf("[OTA] lista: actualizar con tools\\subir_ota.ps1 (jivo.local / %s)\n", WiFi.localIP().toString().c_str());
}

}  // namespace

namespace ota {

void begin() {
    const esp_partition_t* run = esp_ota_get_running_partition();
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(run, &st);
    Serial.printf("[OTA] firmware en %s%s | ultimo reinicio: %s\n", run ? run->label : "?",
                  st == ESP_OTA_IMG_PENDING_VERIFY ? " (NUEVO, a prueba 60 s)" : "", resetReason());
}

void update(uint32_t now) {
    if (!started && net::connected()) {
        started = true;
        if (strlen(JIVO_OTA_PASSWORD) < 8) Serial.println(F("[OTA] apagada: falta JIVO_OTA_PASSWORD (8+ letras) en secrets.h"));
        else startOta();
    }
    if (started && strlen(JIVO_OTA_PASSWORD) >= 8) ArduinoOTA.handle();

    // Firmware a prueba: se acepta tras 60 s funcionando CON WiFi (si rompiera el
    // WiFi ya no se podria arreglar sin cable). Sin WiFi en 5 min: reinicia y el
    // bootloader vuelve al anterior.
    if (!validated && now > HEALTHY_MS) {
        const esp_partition_t* run = esp_ota_get_running_partition();
        esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
        const bool pending = esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
        if (!pending) {
            validated = true;
        } else if (net::connected()) {
            validated = true;
            esp_ota_mark_app_valid_cancel_rollback();
            Serial.println(F("[OTA] firmware nuevo aceptado (60 s funcionando con WiFi)"));
        } else if (now > 5 * 60000 && !net::portalActive()) {
            Serial.println(F("[OTA] el firmware nuevo no conecta al WiFi en 5 min: vuelvo al anterior"));
            delay(200);
            esp_restart();
        }
    }
}

bool active() { return busy.load(); }

}  // namespace ota
