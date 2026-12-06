#pragma once
// =============================================================================
//  ai.h - Motor de IA de Jivo: Gemini Live API (voz -> voz) por WebSocket.
//
//  Una conversacion es una sesion WebSocket TLS con Google:
//    - se abre al reconocer "Jivo" (prepare) o al enviar la frase (ask),
//    - se envia la frase grabada (16 kHz) marcando inicio y fin de la voz,
//    - la respuesta llega como AUDIO (voz "Leda", 24 kHz) y suena por el
//      altavoz MIENTRAS llega, con la boca sincronizada,
//    - las acciones (alarma, temporizador, cantar, volumen, dormir, parar)
//      llegan como llamadas a funciones y se ejecutan en el robot,
//    - la sesion sigue abierta unos segundos para seguir hablando.
//  Todo corre en una tarea propia (core 0); nada de esto bloquea.
// =============================================================================

#include <Arduino.h>

namespace ai {

struct Result {
    bool     ok = false;
    String   error;            // "sin_red", "conexion", "limite", "tiempo", ...
    String   heard;            // lo que entendio
    String   said;             // lo que respondio
    String   song;             // si pidio cantar: id de la cancion
    bool     sleep = false;    // pidio dormir
    bool     stop  = false;    // pidio parar
    bool     audio = false;    // hubo voz de respuesta
    uint32_t firstAudioMs = 0, totalMs = 0;
};

bool begin();

// Hay WiFi, hora y clave.
bool available();

// Abre la sesion por adelantado (ahorra ~1 s). Se puede llamar varias veces.
void prepare();

// Envia una frase (16 kHz mono, se copia). La respuesta suena sola.
bool ask(const int16_t* pcm, size_t samples);

bool busy();               // hay una pregunta en curso
bool done();               // termino (consume el aviso)
bool waitingFirstAudio();  // enviado, aun sin voz de respuesta
const Result& result();

void endSession();         // cierra la conversacion (la siguiente empieza de cero)

}  // namespace ai
