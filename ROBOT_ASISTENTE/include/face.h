#pragma once
// =============================================================================
//  face.h - API publica del rostro animado.
//
//  El rostro corre en su PROPIA tarea FreeRTOS (core 1 por defecto), a ritmo
//  fijo (FACE_FPS). Todas las funciones de esta API son seguras para llamarse
//  desde cualquier tarea (audio, IA, red, loop()...): solo dejan "peticiones"
//  atomicas que la tarea de render recoge en el siguiente frame.
//
//  Uso:
//      face::begin();
//      setExpression(LISTENING);
//      face::setAudioLevel(nivelMicrofono);   // opcional, 0..1
//      setExpression(SPEAKING);
//      face::setMouthLevel(nivelVoz);         // opcional, 0..1 (TTS)
// =============================================================================

#include <Arduino.h>
#include "expressions.h"

namespace face {

// "Tono" con el que habla el robot: modifica los ojos durante SPEAKING.
enum class Mood : uint8_t {
    NEUTRAL,   // ojos normales
    HAPPY,     // ojos sonrientes
    EXCITED,   // ojos grandes y saltitos
    CURIOUS,   // cabeza ladeada (preguntas)
    CARING,    // tierno: ojos suaves y color rosado
    CALM,      // tranquilo: parpados relajados (cuentos, buenas noches)
};

// Indicador de conexion en la esquina superior izquierda.
enum class Net : uint8_t {
    HIDDEN,       // sin indicador
    CONNECTING,   // conectando al WiFi: las ondas se llenan una a una
    ONLINE,       // conectado y con IA: se ve 3 s y desaparece
    OFFLINE,      // sin WiFi hace rato: ondas ambar tachadas
    NO_AI,        // hay WiFi pero el servidor / la IA no responde: punto ambar
    PORTAL,       // modo configuracion: "WiFi: Jivo-Config"
};
void setNetStatus(Net n);

// Inicializa pantalla y arranca la tarea de render. false si falla la pantalla.
bool begin();

// Cambia la expresion (transicion suave automatica).
void       setExpression(Expression e);
Expression getExpression();

// Nivel de audio del microfono (0..1) para LISTENING.
// Valor negativo = sin microfono -> animacion automatica.
void setAudioLevel(float level);

// Nivel de apertura de boca (0..1) para SPEAKING, p.ej. envolvente del TTS.
// Valor negativo = animacion automatica de "silabas".
void setMouthLevel(float level);

// Tono de la proxima frase (se aplica mientras la expresion sea SPEAKING).
void setSpeakingMood(Mood m);

// Forzar la direccion de la mirada (-1..1, -1..1). clearLook() la libera.
void lookAt(float x, float y);
void clearLook();

// Ejecuta la prueba de colores de pantalla (no bloqueante).
void runDisplayTest();
bool isTestRunning();

// Inversion de color del panel (diagnostico).
void toggleInvert();

// Estadisticas
float    fps();
uint32_t frameTimeUs();   // tiempo medio de dibujo+envio de un frame

}  // namespace face

// Atajo global solicitado:  setExpression(HAPPY);
inline void setExpression(Expression e) { face::setExpression(e); }
