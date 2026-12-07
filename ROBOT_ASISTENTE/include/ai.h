#pragma once
// =============================================================================
//  ai.h - Motor de IA de Jivo: voz -> voz a traves del SERVIDOR de JIVO
//  (carpeta servidor/), que habla con OpenAI Realtime y guarda la clave.
//
//  Una conversacion es una sesion WebSocket (ws:// o wss://) con el servidor:
//    - se abre al reconocer "Jivo" (prepare) o al enviar la frase (ask),
//    - se envia la frase grabada (PCM 16 kHz binario) y un aviso de fin,
//    - la respuesta llega como AUDIO (PCM 16 kHz) y suena por el altavoz
//      MIENTRAS llega, con la boca sincronizada,
//    - las acciones (alarma, temporizador, cantar, volumen, dormir, parar)
//      llegan como llamadas a funciones y se ejecutan en el robot,
//    - la sesion (y lo hablado) sigue abierta AI_HISTORY_RESET_MS sin hablar.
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
    String   music;            // si pidio un audio de la biblioteca (musica, animal, efecto): su id
    bool     sleep = false;    // pidio dormir
    bool     stop  = false;    // pidio parar
    bool     celebrate = false;  // el nino gano o logro algo: cara de celebracion
    bool     audio = false;    // hubo voz de respuesta
    bool     interrupted = false;  // cortada porque el nino hablo encima
    uint32_t firstAudioMs = 0, totalMs = 0;
};

bool begin();

// Hay WiFi, hora y clave.
bool available();

// Abre la sesion por adelantado (ahorra ~1 s). Se puede llamar varias veces.
void prepare();

// Envia una frase (16 kHz mono, se copia). La respuesta suena sola.
bool ask(const int16_t* pcm, size_t samples);

// --- Voz en directo: se envia MIENTRAS el nino habla (menos espera al final) ---
// streamStart(pos): empieza a enviar el microfono desde esa posicion (mic::phraseStartPos()).
// streamEnd(): la frase termino (envia hasta mic::lastPhraseEnd() y espera la respuesta).
// streamCancel(): no era para la IA (ruido, palmadas): se descarta lo enviado.
bool streamStart(uint32_t micPos);
void streamEnd();
void streamCancel();
bool streaming();          // hay un envio en directo en curso (aun sin streamEnd)

// El nino hablo encima de Jivo: corta su voz y avisa al servidor de lo que
// alcanzo a sonar (el modelo olvida el resto). La tarea queda libre enseguida.
void interrupt();

bool reachable();          // el ultimo intento con el servidor funciono (true si aun no se intento)
bool busy();               // hay una pregunta en curso
bool done();               // termino (consume el aviso)
bool waitingFirstAudio();  // enviado, aun sin voz de respuesta
const Result& result();

void endSession();

// Reproduce un audio de la biblioteca del servidor (tras reproducir_audio).
// La cara la elige el servidor. Termina con done(); interrupt() lo corta.
bool playMusic(const char* id);         // cierra la conversacion (la siguiente empieza de cero)

}  // namespace ai
