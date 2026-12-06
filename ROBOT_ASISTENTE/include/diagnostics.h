#pragma once
// =============================================================================
//  diagnostics.h - Verificacion del hardware al arrancar (Flash, PSRAM, RAM).
// =============================================================================

#include <Arduino.h>

namespace diagnostics {

// Imprime chip, flash (configurada y real), PSRAM y RAM interna.
void printReport(Print& out);

// Escribe y verifica un patron en PSRAM. Devuelve true si todo coincide.
bool psramSelfTest(Print& out, size_t bytes = 1024 * 1024);

}  // namespace diagnostics
