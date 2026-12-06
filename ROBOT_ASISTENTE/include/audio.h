#pragma once
// =============================================================================
//  audio.h - Modulo de audio del robot (MAX98357A por I2S estandar, ESP-IDF 5).
//
//  Corre en su propia tarea FreeRTOS (core 0). Las funciones de esta API solo
//  envian ordenes por una cola: no bloquean y se pueden llamar desde cualquier
//  tarea. Mientras suena, la boca del rostro (SPEAKING) sigue al sonido.
//
//  Formato fijo: AUDIO_SAMPLE_RATE (16 kHz), 16 bit con signo, mono.
// =============================================================================

#include <Arduino.h>

#include "voice_clips.h"

namespace audio {

// Nota de una melodia: frecuencia en Hz (0 = silencio) y duracion en ms.
struct Note {
    uint16_t hz;
    uint16_t ms;
};

// Inicia el I2S y la tarea de audio. false si falla (el motivo sale por Serial).
bool begin();

// Reproduce un tono senoidal (con rampas anti "click").
// levelDb: nivel de este tono en dBFS (NAN = volumen general). freqHz 0 = silencio.
bool playTone(float freqHz, uint32_t durationMs, float levelDb = NAN);

// Reproduce una frase pregrabada (voice_clips.h). La boca del rostro se mueve
// segun el volumen real de la voz, sincronizada con lo que sale del altavoz.
bool playClip(const Clip& clip);

// "Canta" una melodia con un timbre suave; la boca sigue cada nota.
// El array debe seguir existiendo mientras suena (p. ej. static const).
bool playMelody(const Note* notes, size_t count);

// --- Voz en streaming (respuestas de la IA mientras llegan por internet) ---
// streamBegin() empieza una reproduccion; streamWrite() anade PCM de 16 kHz
// (desde cualquier tarea; no bloquea salvo si el buffer de 20 s esta lleno);
// streamEnd() indica que no llegara mas audio.
bool streamBegin();
void streamWrite(const int16_t* pcm, size_t samples);
void streamEnd();
void streamAbort();   // corta en seco (con fundido)

// Para lo que este sonando (con fundido corto).
void stop();

bool  isPlaying();
float outputLevelDb();      // nivel (dBFS) de lo que sale ahora por el altavoz; -90 si nada
uint32_t streamPlayedMs();  // ms de la respuesta en streaming que ya sonaron
void  setVolumeDb(float db);   // -30 .. 0 dBFS
float volumeDb();

}  // namespace audio
