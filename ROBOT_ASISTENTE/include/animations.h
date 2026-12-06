#pragma once
// =============================================================================
//  animations.h - Utilidades de animacion independientes del dibujo:
//  suavizado, curvas de easing, parpadeo natural y generador de "habla".
//  Todo se basa en millis()/dt: nada bloquea.
// =============================================================================

#include <Arduino.h>
#include <math.h>

namespace anim {

inline float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

// Acercamiento exponencial independiente del framerate.
// rate = "velocidad" (1/s). Valores 6..20 dan transiciones suaves.
inline float approach(float cur, float target, float rate, float dt) {
    return cur + (target - cur) * (1.f - expf(-rate * dt));
}

inline float easeInQuad(float t)  { return t * t; }
inline float easeOutQuad(float t) { return 1.f - (1.f - t) * (1.f - t); }
inline float easeInOut(float t)   { return t < .5f ? 2.f * t * t : 1.f - powf(-2.f * t + 2.f, 2.f) * .5f; }
inline float easeOutBack(float t) {
    const float c1 = 1.70158f, c3 = c1 + 1.f;
    return 1.f + c3 * powf(t - 1.f, 3.f) + c1 * powf(t - 1.f, 2.f);
}

// Numero aleatorio flotante en [a, b].
inline float frand(float a, float b) { return a + (b - a) * (float)(esp_random() & 0xFFFF) / 65535.f; }

// -----------------------------------------------------------------------------
// Parpadeo natural: intervalo aleatorio, cierre rapido, apertura algo mas lenta
// y, a veces, doble parpadeo.
// -----------------------------------------------------------------------------
class Blinker {
public:
    void configure(uint32_t now, bool enabled, uint16_t minMs, uint16_t maxMs);
    void trigger(uint32_t now);            // fuerza un parpadeo inmediato
    void update(uint32_t now);
    float openness() const { return open_; }  // 1 = abierto, 0 = cerrado

private:
    enum State : uint8_t { OPEN, CLOSING, CLOSED, OPENING };
    void schedule(uint32_t now);

    State    state_       = OPEN;
    uint32_t t0_          = 0;
    uint32_t next_        = 2000;
    uint16_t minMs_       = 2500;
    uint16_t maxMs_       = 6000;
    bool     enabled_     = true;
    bool     doubleDone_  = false;
    float    open_        = 1.f;
};

// -----------------------------------------------------------------------------
// Generador de nivel de boca para SPEAKING cuando aun no hay audio real:
// imita silabas (aperturas aleatorias rapidas con pausas cortas).
// -----------------------------------------------------------------------------
class SpeechSynth {
public:
    float update(uint32_t now, float dt);
private:
    float    level_  = 0.f;
    float    target_ = 0.f;
    uint32_t next_   = 0;
};

// Pulso de latido (dos golpes por ciclo) en [0, 1].
float heartbeat(float timeSec, float periodSec = 1.0f);

}  // namespace anim
