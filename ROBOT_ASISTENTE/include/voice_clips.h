#pragma once
// =============================================================================
//  voice_clips.h - Frases pregrabadas incrustadas en el firmware (Flash).
//
//  Cada clip se genera con tools/generar_voz.ps1 (TTS de Windows, sin internet)
//  y queda en src/clips/clip_<nombre>.cpp. Formato: 16 kHz, 16 bit, mono.
//  Las constantes "const" del ESP32 se leen directamente de la Flash mapeada:
//  no ocupan RAM.
// =============================================================================

#include <stddef.h>
#include <stdint.h>

namespace audio {

struct Clip {
    const int16_t* samples;
    size_t         count;   // numero de muestras
    const char*    text;    // texto de la frase (para el log)
};

}  // namespace audio

// ---- Clips disponibles (lista generada por tools/generar_todas.ps1) ----------
#include "voice_clips_list.h"
