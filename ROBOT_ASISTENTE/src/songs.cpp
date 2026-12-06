#include "songs.h"

#include <string.h>

namespace {

constexpr uint16_t G4 = 392, A4 = 440, B4 = 494, C5 = 523, D5 = 587, E5 = 659, F5 = 698, G5 = 784,
                   A5 = 880, B5 = 988, C6 = 1047, R = 0;

// "Estrellita, donde estas" (melodia tradicional francesa del s. XVIII)
constexpr uint16_t Q = 430, H = 860;
const audio::Note STAR[] = {
    {C5,Q},{C5,Q},{G5,Q},{G5,Q},{A5,Q},{A5,Q},{G5,H},
    {F5,Q},{F5,Q},{E5,Q},{E5,Q},{D5,Q},{D5,Q},{C5,H},
    {G5,Q},{G5,Q},{F5,Q},{F5,Q},{E5,Q},{E5,Q},{D5,H},
    {G5,Q},{G5,Q},{F5,Q},{F5,Q},{E5,Q},{E5,Q},{D5,H},
    {C5,Q},{C5,Q},{G5,Q},{G5,Q},{A5,Q},{A5,Q},{G5,H},
    {F5,Q},{F5,Q},{E5,Q},{E5,Q},{D5,Q},{D5,Q},{C5,H},
};

// "Cumpleanos feliz" (melodia de dominio publico)
constexpr uint16_t E8 = 300, E4 = 400, E2 = 800;
const audio::Note BIRTHDAY[] = {
    {G4,E8},{G4,E8/2},{A4,E4},{G4,E4},{C5,E4},{B4,E2},
    {G4,E8},{G4,E8/2},{A4,E4},{G4,E4},{D5,E4},{C5,E2},
    {G4,E8},{G4,E8/2},{G5,E4},{E5,E4},{C5,E4},{B4,E4},{A4,E2},
    {F5,E8},{F5,E8/2},{E5,E4},{C5,E4},{D5,E4},{C5,E2},
};

// "Martinillo" (Frere Jacques, tradicional)
constexpr uint16_t M = 380, MM = 760, MS = 190;
const audio::Note MARTIN[] = {
    {C5,M},{D5,M},{E5,M},{C5,M}, {C5,M},{D5,M},{E5,M},{C5,M},
    {E5,M},{F5,M},{G5,MM},       {E5,M},{F5,M},{G5,MM},
    {G5,MS},{A5,MS},{G5,MS},{F5,MS},{E5,M},{C5,M}, {G5,MS},{A5,MS},{G5,MS},{F5,MS},{E5,M},{C5,M},
    {C5,M},{G4,M},{C5,MM},       {C5,M},{G4,M},{C5,MM},
};

// Alarma: arpegio alegre (no estridente) con pausa
const audio::Note ALARM[] = {
    {C5,120},{E5,120},{G5,120},{C6,260},{R,180},{G5,120},{C6,320},{R,600},
};

const songs::Song SONGS[] = {
    {"estrellita", "Estrellita",       STAR,     sizeof(STAR) / sizeof(STAR[0])},
    {"cumpleanos", "Cumpleanos feliz", BIRTHDAY, sizeof(BIRTHDAY) / sizeof(BIRTHDAY[0])},
    {"martinillo", "Martinillo",       MARTIN,   sizeof(MARTIN) / sizeof(MARTIN[0])},
};
const songs::Song ALARM_SONG = {"alarma", "Alarma", ALARM, sizeof(ALARM) / sizeof(ALARM[0])};

}  // namespace

namespace songs {

const Song& byId(const char* id) {
    if (id) for (const Song& s : SONGS) if (strcmp(s.id, id) == 0) return s;
    return SONGS[0];
}
const Song& star()  { return SONGS[0]; }
const Song& alarm() { return ALARM_SONG; }

}  // namespace songs
