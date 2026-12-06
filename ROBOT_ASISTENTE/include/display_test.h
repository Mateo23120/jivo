#pragma once
// =============================================================================
//  display_test.h - Prueba de pantalla no bloqueante (colores y geometria).
//  Sirve para verificar que el controlador es ST7789 y que la configuracion
//  (inversion, orden RGB, offsets, rotacion) es correcta.
// =============================================================================

#include "display.h"

class DisplayTest {
public:
    void start(uint32_t now);
    // Dibuja el paso actual en el canvas. Devuelve false cuando termina.
    bool update(LGFX_Sprite& c, uint32_t now);
    bool running() const { return running_; }

private:
    bool     running_  = false;
    uint32_t t0_       = 0;
    int      lastStep_ = -1;
};
