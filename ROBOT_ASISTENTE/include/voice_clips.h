#pragma once
// =============================================================================
//  voice_clips.h - Frases pregrabadas (16 kHz, 16 bit, mono).
//
//  Cada clip se genera con tools/generar_voz.ps1 en clips/clip_<nombre>.cpp y
//  tools/empaquetar_clips.py los junta en la particion "clips" de la Flash
//  (fuera del firmware, para que quepan dos firmwares y se pueda actualizar
//  por WiFi). clips::begin() mapea esa particion: el audio se lee directo de
//  la Flash, sin ocupar RAM. Hasta entonces (o si la particion no corresponde)
//  cada clip tiene count = 0 y no suena.
// =============================================================================

#include <stddef.h>
#include <stdint.h>

namespace audio {

struct Clip {
    const int16_t* samples;
    size_t         count;   // numero de muestras
    const char*    text;    // texto de la frase (para el log)
};

// Posicion de cada clip dentro de la particion (tabla generada)
struct ClipEntry {
    Clip*    clip;
    uint32_t offset;   // bytes desde el inicio de la particion
    uint32_t count;    // muestras
};

}  // namespace audio

namespace clips {
// Mapea la particion "clips" y apunta cada CLIP_ a su audio. false (y aviso por
// Serial) si falta o es de otra version: grabala con tools/subir_clips.ps1.
bool begin();
}  // namespace clips

// ---- Clips disponibles (lista generada por tools/generar_todas.ps1) ----------
#include "voice_clips_list.h"
