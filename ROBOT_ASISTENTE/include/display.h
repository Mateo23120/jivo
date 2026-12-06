#pragma once
// =============================================================================
//  display.h - Capa de bajo nivel de la pantalla (LovyanGFX + ST7789).
//
//  El dibujo NUNCA se hace directamente sobre la pantalla: se dibuja en un
//  framebuffer completo (sprite de 240x135x16bit = 64.8 KB) y se envia de una
//  sola vez por SPI+DMA en present(). Asi no hay parpadeo ni "tearing" visible.
//
//  Solo la tarea de render debe llamar a estas funciones.
// =============================================================================

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

namespace display {

// Inicializa el bus SPI, el panel y el framebuffer. Devuelve false si falla.
bool begin();

// Framebuffer donde se dibuja cada frame.
LGFX_Sprite& canvas();

// Envia el framebuffer a la pantalla.
void present();

// Ancho / alto logicos (tras la rotacion).
int width();
int height();

// Inversion de color del panel (para verificar la configuracion).
void setInvert(bool on);
bool invert();

// true si el framebuffer quedo en PSRAM (fallback si no hay RAM interna).
bool framebufferInPsram();

// Color RGB888 -> RGB565.
static inline uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return lgfx::color565(r, g, b);
}

}  // namespace display
