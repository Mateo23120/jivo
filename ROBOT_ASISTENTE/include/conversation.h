#pragma once
// =============================================================================
//  conversation.h - "Cerebro" de Jivo: microfono + palabra "Jivo" + IA + voz +
//  rostro + alarmas.
//
//  "Jivo"                  -> "¡Ey, que tal! Dime, ¿que necesitas?" y escucha
//  "Jivo, cuentame un cuento" / "Jivo, pon una cancion" / "Jivo, pon una alarma
//  a las siete" / "Jivo, ¿que hora es?" ... -> la IA lo entiende y Jivo lo hace
//  Tras responder, 7 s para seguir hablando sin repetir "Jivo".
//
//  Palmadas (funcionan sin internet): 1 cuento, 2 adivinanza, 3 cancion,
//  4 aprender el nombre "Jivo".  90 s sin nadie -> se duerme.
//  Sin internet o sin clave: respuestas y juegos pregrabados.
// =============================================================================

#include <Arduino.h>

#include "voice_clips.h"

namespace conversation {

void begin(bool audioOk, bool micOk);
void update(uint32_t now);   // llamar en cada vuelta de loop()

void greet();
void bootGreeting();         // al arrancar: saluda, o pide aprender su nombre si no lo sabe
void tellStory();
void askRiddle();
void sing();
void enrollName();           // aprender "Jivo" (5 ejemplos)
void askAiWithSample();      // prueba: envia a la IA una frase grabada de ejemplo
void replayLastUtterance();
void playAudio(const char* id);   // prueba: un audio de la biblioteca del servidor (musica, animal, efecto)

void cancel();
bool busy();

}  // namespace conversation
