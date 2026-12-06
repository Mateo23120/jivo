#pragma once
// =============================================================================
//  alarms.h - Alarmas (a una hora, se guardan aunque se apague) y
//  temporizadores (dentro de N segundos). Necesitan la hora de internet.
// =============================================================================

#include <Arduino.h>

namespace alarms {

constexpr int MAX_ALARMS = 6;
constexpr int MAX_TIMERS = 3;

void begin();

// Alarma para la proxima vez que sean hh:mm. false si no cabe o la hora no es valida.
bool addAlarm(int hour, int minute, const char* label);
// Temporizador dentro de 'seconds' segundos.
bool addTimer(uint32_t seconds, const char* label);
void clearAll();

// Llamar periodicamente: devuelve true (una vez) cuando vence algo y copia su etiqueta.
bool due(String& label, bool& isTimer);

// Texto para la IA, p. ej. "alarma 07:30 (ir al cole); temporizador en 4 min".
String describe();

}  // namespace alarms
