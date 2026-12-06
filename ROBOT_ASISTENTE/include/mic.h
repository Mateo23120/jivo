#pragma once
// =============================================================================
//  mic.h - Microfono MAX9814 por ADC continuo (DMA) del ESP32-S3.
//
//  Una tarea propia (core 0) lee el ADC a 16 kHz sin usar CPU en la espera,
//  quita el nivel de reposo, mide el volumen cada 20 ms y detecta cuando
//  alguien habla (VAD con ruido de fondo adaptativo). Ademas guarda la ultima
//  frase en PSRAM: lista para enviarla a un reconocedor de voz en el futuro.
//
//  Todas las funciones son seguras desde cualquier tarea y no bloquean.
// =============================================================================

#include <Arduino.h>

#include "voice_clips.h"

namespace mic {

enum class EventType : uint8_t {
    SPEECH_START,   // empezo a hablar alguien
    SPEECH_END,     // termino una frase (durationMs = duracion de la voz)
    CLAPS,          // serie de palmadas terminada (count = cuantas)
    BARGE_IN,       // alguien habla ENCIMA de Jivo: la frase ya esta en curso (como SPEECH_START)
};

struct Event {
    EventType type;
    uint8_t   count;      // CLAPS: numero de palmadas seguidas
    uint32_t  durationMs;
    float     peakDb;     // pico de la frase (dBFS, banda de voz)
    float     aboveDb;    // cuanto supero el pico al ruido de fondo
    float     modDb;      // variacion del nivel (desv. tipica): voz > ~3 dB, ruido plano < 2 dB
    bool      isSpeech;   // SPEECH_END: paso las pruebas de voz real
};

// Inicia ADC, buffers en PSRAM y la tarea. false si falla (motivo por Serial).
bool begin();

// Siguiente evento pendiente. false si no hay ninguno (no bloquea).
bool poll(Event& e);

// Mientras el robot habla, el microfono se "tapa" para no oirse a si mismo.
void setMuted(bool muted);

float levelDb();       // volumen actual (dBFS)
float noiseFloorDb();  // ruido de fondo estimado (dBFS)
float level01();       // volumen relativo al ruido, 0..1 (para las barras del rostro)
bool  voiceActive();
float biasVolts();     // nivel de reposo de OUT (deberia ser ~1.25 V)

// Medidor por Serial cada 200 ms (calibracion). Mientras Jivo habla muestra
// tambien el eco: ref (lo que sale por el altavoz), acoplamiento y exceso.
void setMeter(bool on);
bool meter();

// Copia de la ultima frase grabada (16 kHz mono, normalizada), en PSRAM.
// false si aun no hay ninguna.
bool lastUtterance(audio::Clip& out);

// Copia de la frase EN CURSO (desde que empezo a hablar hasta ahora): sirve
// para reconocer "Jivo" antes de que termine la frase y ganar tiempo.
bool currentPhrase(audio::Clip& out);

// --- Lectura continua (enviar la voz mientras se habla) ---
// Posiciones = contador de muestras desde el arranque (no da la vuelta en la practica).
uint32_t phraseStartPos();   // inicio de la frase en curso (con 300 ms previos)
uint32_t lastPhraseEnd();    // fin de la ultima frase terminada (sin el silencio final)
// Copia hasta max muestras desde pos (sin normalizar) y avanza pos. Si pos ya
// se sobrescribio, salta a lo mas antiguo disponible. Devuelve cuantas copio.
size_t read(uint32_t& pos, int16_t* out, size_t max);

// Depuracion: envia por Serial los ultimos ms de audio crudo en base64
// (entre lineas "[DUMP] BEGIN" y "[DUMP] END"). Bloquea unos segundos.
void dump(Print& out, uint32_t ms);

}  // namespace mic
