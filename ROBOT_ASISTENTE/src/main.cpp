// =============================================================================
//  ROBOT ASISTENTE INFANTIL "JIVO"
//  ESP32-S3-N16R8 + IPS 1.14" ST7789 + MAX98357A (I2S) + MAX9814 (microfono)
//
//  Arranque:
//    1. Diagnostico de hardware por Serial (Flash 16 MB, PSRAM 8 MB).
//    2. Prueba de pantalla (~12 s) y saludo "Hola, soy Jivo...".
//    3. Hablale y te responde; palmadas: 1 cuento, 2 adivinanza, 3 cancion.
//
//  Comandos por el Monitor Serie (115200 baudios): pulsa h para la lista.
//
//  Cada subsistema corre en su propia tarea:
//    core 1: rostro (50 FPS)        core 0: audio, microfono (y WiFi en el futuro)
//  loop() solo coordina: comandos serie, demo y conversation::update().
// =============================================================================

#include <Arduino.h>

#include "ai.h"
#include "alarms.h"
#include "audio.h"
#include "config.h"
#include "conversation.h"
#include "diagnostics.h"
#include "face.h"
#include "kws.h"
#include "mic.h"
#include "net.h"
#include "ota.h"
#include "pins.h"
#include "voice_clips.h"

namespace {

const Expression DEMO_SEQUENCE[] = {
    IDLE, HAPPY, LISTENING, THINKING, SPEAKING, SURPRISED, SAD, LOVE, ERROR, CONFUSED, CELEBRATE, CONNECTING, SLEEPING,
};
constexpr uint8_t DEMO_LEN = sizeof(DEMO_SEQUENCE) / sizeof(DEMO_SEQUENCE[0]);

bool     demoActive = DEMO_AUTO_START;
uint8_t  demoIndex  = 0;
uint32_t demoNextMs = 0;
uint32_t statsNext  = 0;
bool     faceOk     = false;
bool     audioOk    = false;
bool     micOk      = false;
bool     greeted    = false;

// -----------------------------------------------------------------------------
// Diagnostico de audio (tecla w): separa problemas de altavoz, potencia o
// alimentacion. Escucha cada tono y anota los numeros que suenan mal.
// -----------------------------------------------------------------------------
void runAudioDiag() {
    if (!audioOk) { Serial.println(F("[DIAG] audio no iniciado")); return; }
    struct T { float hz; float db; };
    static const T SEQ[] = {
        // A) Frecuencias a nivel bajo (-15 dBFS, ~0.1 W): respuesta del altavoz
        {150, -15}, {300, -15}, {600, -15}, {1000, -15}, {2000, -15}, {4000, -15},
        // B) 1 kHz subiendo el nivel: potencia / alimentacion
        {1000, -12}, {1000, -9}, {1000, -6}, {1000, -3}, {1000, 0},
    };
    conversation::cancel();
    demoActive = false;
    setExpression(LISTENING);
    audio::stop();
    Serial.println(F("\n[DIAG] === Diagnostico de audio (1.2 s por tono) ==="));
    int i = 0;
    for (const T& t : SEQ) {
        ++i;
        const char* note = i == 1 ? "   <- A: frecuencias a volumen bajo"
                         : (i == 7 ? "   <- B: 1 kHz subiendo volumen" : "");
        Serial.printf("  %2d) %5.0f Hz a %4.0f dBFS%s\n", i, t.hz, t.db, note);
        audio::playTone(t.hz, 1200, t.db);
        audio::playTone(0, 600);   // silencio entre tonos
    }
    Serial.println(F("[DIAG] Anota que numeros suenan rasposos, con zumbido o vibracion.\n"));
}

void printHelp() {
    Serial.println(F("Comandos:"));
    for (uint8_t i = 0; i < EXPRESSION_COUNT; ++i)
        Serial.printf("  %u -> %s\n", i, expressionName((Expression)i));
    Serial.println(F("  n -> siguiente expresion   d -> demo on/off"));
    Serial.println(F("  t -> prueba de pantalla    i -> invertir colores"));
    Serial.println(F("  p -> diagnostico PSRAM     h -> ayuda"));
    Serial.println(F("  v -> saludo \"Hola, soy Jivo\""));
    Serial.println(F("  c -> cuento (1 palmada)   g -> adivinanza (2)   j -> cancion (3)"));
    Serial.println(F("  e -> ensenarle su nombre \"Jivo\" (4 palmadas)   E -> borrar ejemplos del nombre"));
    Serial.println(F("  q -> prueba de IA (envia \"Jivo, ¿que hora es?\")   s -> estado (WiFi, IA, alarmas)"));
    Serial.println(F("  z -> portal WiFi \"Jivo-Config\" para cambiar red o clave"));
    Serial.println(F("  m -> medidor del microfono on/off (calibracion)"));
    Serial.println(F("  r -> repetir por el altavoz tu ultima frase (calidad del microfono)"));
    Serial.println(F("  w -> diagnostico de audio (altavoz / potencia / alimentacion)"));
    Serial.println(F("  a -> tono de prueba 440 Hz (SPEAKING)   x -> parar audio"));
    Serial.println(F("  b -> musica para bailar del servidor   B -> sonido de vaca del servidor"));
    Serial.println(F("  + / - -> volumen (pasos de 3 dB)\n"));
}

void showExpression(Expression e, const char* origin) {
    setExpression(e);
    Serial.printf("[FACE] %-9s (%s)\n", expressionName(e), origin);
}

void handleSerial() {
    while (Serial.available()) {
        const char ch = (char)Serial.read();
        if (ch >= '0' && ch <= '9') {
            conversation::cancel();
            demoActive = false;
            showExpression((Expression)(ch - '0'), "manual");
        } else switch (ch) {
            case 'n': case 'N': {
                conversation::cancel();
                demoActive = false;
                Expression e = (Expression)((face::getExpression() + 1) % EXPRESSION_COUNT);
                showExpression(e, "manual");
                break;
            }
            case 'd': case 'D':
                demoActive = !demoActive;
                demoNextMs = millis();
                Serial.printf("[DEMO] %s\n", demoActive ? "activada" : "detenida");
                break;
            case 't': case 'T':
                face::runDisplayTest();
                break;
            case 'i': case 'I':
                face::toggleInvert();
                Serial.println(F("[TFT] Inversion de color cambiada"));
                break;
            case 'p': case 'P':
                diagnostics::printReport(Serial);
                break;
            case 'a': case 'A':
                if (!audioOk) { Serial.println(F("[AUDIO] no iniciado")); break; }
                conversation::cancel();
                demoActive = false;
                showExpression(SPEAKING, "audio");
                audio::playTone(440.0f, 2000);
                break;
            case 'v': case 'V':
                demoActive = false;
                conversation::greet();
                break;
            case 'e': demoActive = false; conversation::cancel(); conversation::enrollName(); break;
            case 'E': kws::clear(); break;
            case 'q': case 'Q': demoActive = false; conversation::cancel(); conversation::askAiWithSample(); break;
            case 'z': case 'Z': net::startPortal(); break;
            case 's': case 'S':
                Serial.printf("[ESTADO] WiFi %s (%d dBm) | hora %s | IA %s | \"Jivo\": %d ejemplos (umbral %.2f)\n",
                              net::connected() ? "OK" : "no", net::rssi(), net::localTimeText().c_str(),
                              ai::available() ? "lista" : "no", kws::count(), kws::threshold());
                Serial.printf("[ESTADO] alarmas: %s | volumen %.0f dBFS\n", alarms::describe().c_str(), audio::volumeDb());
                break;
            case 'c': case 'C': demoActive = false; conversation::cancel(); conversation::tellStory(); break;
            case 'g': case 'G': demoActive = false; conversation::cancel(); conversation::askRiddle(); break;
            case 'j': case 'J': demoActive = false; conversation::cancel(); conversation::sing();      break;
            case 'm': case 'M':
                if (!micOk) { Serial.println(F("[MIC] no iniciado")); break; }
                mic::setMeter(!mic::meter());
                Serial.printf("[MIC] medidor %s\n", mic::meter() ? "activado" : "desactivado");
                break;
            case 'r': case 'R':
                demoActive = false;
                conversation::replayLastUtterance();
                break;
            case 'w': case 'W':
                runAudioDiag();
                break;
            case 'k': case 'K':
                if (micOk) mic::dump(Serial, 2000);   // depuracion: 2 s de audio crudo
                break;
            case 'b': conversation::playAudio("baile_robot"); break;   // musica del servidor
            case 'B': conversation::playAudio("vaca"); break;          // sonido corto del servidor
            case 'x': case 'X':
                conversation::cancel();
                audio::stop();
                Serial.println(F("[AUDIO] parado"));
                break;
            case '+':
                audio::setVolumeDb(audio::volumeDb() + 3.0f);
                Serial.printf("[AUDIO] volumen %.0f dBFS\n", audio::volumeDb());
                break;
            case '-':
                audio::setVolumeDb(audio::volumeDb() - 3.0f);
                Serial.printf("[AUDIO] volumen %.0f dBFS\n", audio::volumeDb());
                break;
            case 'h': case 'H': case '?':
                printHelp();
                break;
            default: break;   // ignora \r, \n, etc.
        }
    }
}

// Indicador de conexion en la cara (cada 0.5 s). Sin WiFi < 20 s: "conectando".
void updateNetIcon(uint32_t now) {
    static uint32_t next = 0, offSince = 0, happyUntil = 0;
    static bool     autoConnecting = false;
    if ((int32_t)(now - next) < 0) return;
    next = now + 500;
    face::Net n;
    if (net::portalActive()) {
        n = face::Net::PORTAL;
    } else if (!net::connected()) {
        if (!offSince) offSince = now;
        n = now - offSince < 20000 ? face::Net::CONNECTING : face::Net::OFFLINE;
    } else {
        offSince = 0;
        n = (ai::reachable() && net::serverUrl()[0]) ? face::Net::ONLINE : face::Net::NO_AI;
    }
    face::setNetStatus(n);

    // Cara completa de "conectando" solo si Jivo esta libre (sin conversacion ni
    // demo) y con la cara en reposo: nunca interrumpe lo que esta haciendo.
    // Tras 20 s sin red vuelve a IDLE con el aviso pequeno de la esquina, para
    // que no parezca colgado (sigue reintentando y los juegos sin internet funcionan).
    // Solo se deshace el CONNECTING puesto aqui (no el elegido a mano o en la demo).
    const Expression cur = face::getExpression();
    if (cur != CONNECTING) autoConnecting = false;
    if (n == face::Net::CONNECTING) {
        if (cur == IDLE && !conversation::busy() && !demoActive) { face::setExpression(CONNECTING); autoConnecting = true; }
    } else if (autoConnecting) {
        autoConnecting = false;
        face::setExpression(n == face::Net::ONLINE ? HAPPY : IDLE);   // conectado: alegria breve
        if (n == face::Net::ONLINE) happyUntil = now + 1500;
    }
    if (happyUntil && (int32_t)(now - happyUntil) >= 0) {
        happyUntil = 0;
        if (face::getExpression() == HAPPY && !conversation::busy()) face::setExpression(IDLE);
    }
}

void updateDemo(uint32_t now) {
    if (conversation::busy()) { demoNextMs = now + 3000; return; }   // conversando: la demo espera
    if (!demoActive || face::isTestRunning()) {
        if (face::isTestRunning()) demoNextMs = now;
        return;
    }
    if ((int32_t)(now - demoNextMs) < 0) return;
    showExpression(DEMO_SEQUENCE[demoIndex], "demo");
    demoIndex  = (demoIndex + 1) % DEMO_LEN;
    demoNextMs = now + DEMO_STEP_MS;
}

}  // namespace

// =============================================================================
void setup() {
    Serial.begin(115200);

    Serial.println(F("\n\n*** ROBOT ASISTENTE JIVO ***"));
    diagnostics::printReport(Serial);
    ota::begin();
    clips::begin();   // frases de la particion "clips" (antes de que suene nada)

    faceOk = face::begin();
    if (!faceOk) {
        Serial.println(F("[TFT] ERROR: no se pudo iniciar la pantalla / framebuffer"));
        return;
    }
    Serial.printf("[TFT] Pantalla iniciada (rotacion %d, SPI %lu MHz, inv=%d)\n",
                  TFT_ROTATION, (unsigned long)(TFT_SPI_FREQ / 1000000), TFT_INVERT);

    audioOk = audio::begin();
    if (audioOk) {
        Serial.printf("[AUDIO] I2S iniciado: BCLK=%d WS=%d DIN=%d, %d Hz / 16 bit / mono\n",
                      PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT, AUDIO_SAMPLE_RATE);
#if AUDIO_BOOT_BEEP
        audio::playTone(440.0f, 1000);   // pitido de arranque: confirma el altavoz
#endif
    } else {
        Serial.println(F("[AUDIO] no se pudo iniciar; el rostro sigue funcionando"));
    }

    micOk = mic::begin();
    if (micOk) Serial.printf("[MIC] MAX9814 en GPIO %d, %d Hz (comprobando senal...)\n", PIN_MIC_OUT, MIC_SAMPLE_RATE);
    else       Serial.println(F("[MIC] no se pudo iniciar; el robot no reaccionara a la voz"));

    alarms::begin();
    if (!kws::begin()) Serial.println(F("[KWS] no disponible: respondere a cualquier voz"));
    if (!net::begin()) Serial.println(F("[NET] ERROR: no se pudo iniciar la red"));
    if (!ai::begin())  Serial.println(F("[IA] ERROR: no se pudo iniciar"));
    conversation::begin(audioOk, micOk);

#if RUN_DISPLAY_TEST_ON_BOOT
    face::runDisplayTest();
#endif
    setExpression(IDLE);
    printHelp();
}

void loop() {
    const uint32_t now = millis();
    handleSerial();
    ota::update(now);
    if (ota::active()) { vTaskDelay(pdMS_TO_TICKS(5)); return; }   // durante la OTA solo se atiende la OTA
    if (!faceOk) { vTaskDelay(pdMS_TO_TICKS(100)); return; }

    if (!face::isTestRunning()) {
        if (!greeted) { greeted = true; conversation::bootGreeting(); }
        conversation::update(now);
        updateDemo(now);
        updateNetIcon(now);
    }

    if ((int32_t)(now - statsNext) >= 0) {
        statsNext = now + 30000;
        if (!mic::meter())
            Serial.printf("[STATS] %.1f FPS | heap %lu KB | psram libre %lu KB | mic ruido %.0f dBFS | WiFi %s | IA %s\n",
                          face::fps(), (unsigned long)(ESP.getFreeHeap() / 1024),
                          (unsigned long)(ESP.getFreePsram() / 1024), mic::noiseFloorDb(),
                          net::connected() ? "OK" : "no", ai::available() ? "lista" : "no");
    }

    // Cede la CPU a otras tareas (no bloquea animaciones: corren en su tarea).
    vTaskDelay(pdMS_TO_TICKS(5));
}
