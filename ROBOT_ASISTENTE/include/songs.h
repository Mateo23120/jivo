#pragma once
// =============================================================================
//  songs.h - Melodias que Jivo "canta" (todas tradicionales, dominio publico).
// =============================================================================

#include "audio.h"

namespace songs {

struct Song {
    const char*        id;       // nombre que usa la IA
    const char*        title;
    const audio::Note* notes;
    size_t             count;
};

const Song& byId(const char* id);   // desconocido -> estrellita
const Song& star();                 // "Estrellita"
const Song& alarm();                // tono de alarma (corto, se repite)

}  // namespace songs
