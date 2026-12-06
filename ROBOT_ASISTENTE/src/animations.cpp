#include "animations.h"

namespace anim {

static uint32_t randRange(uint32_t lo, uint32_t hi) {
    if (hi <= lo) return lo;
    return lo + esp_random() % (hi - lo + 1);
}

// ------------------------------- Blinker -------------------------------------
void Blinker::configure(uint32_t now, bool enabled, uint16_t minMs, uint16_t maxMs) {
    enabled_ = enabled;
    minMs_   = minMs;
    maxMs_   = maxMs;
    if (state_ == OPEN) schedule(now);
}

void Blinker::schedule(uint32_t now) {
    // 18 % de probabilidad de doble parpadeo
    if (!doubleDone_ && randRange(0, 99) < 18) {
        doubleDone_ = true;
        next_ = now + 140;
    } else {
        doubleDone_ = false;
        next_ = now + randRange(minMs_, maxMs_);
    }
}

void Blinker::trigger(uint32_t now) {
    if (state_ == OPEN) {
        state_ = CLOSING;
        t0_    = now;
    }
}

void Blinker::update(uint32_t now) {
    constexpr float CLOSE_MS = 70.f, HOLD_MS = 45.f, OPEN_MS = 120.f;
    const float el = (float)(now - t0_);
    switch (state_) {
        case OPEN:
            open_ = 1.f;
            if (enabled_ && (int32_t)(now - next_) >= 0) { state_ = CLOSING; t0_ = now; }
            break;
        case CLOSING:
            if (el >= CLOSE_MS) { state_ = CLOSED; t0_ = now; open_ = 0.f; }
            else open_ = 1.f - easeInQuad(el / CLOSE_MS);
            break;
        case CLOSED:
            open_ = 0.f;
            if (el >= HOLD_MS) { state_ = OPENING; t0_ = now; }
            break;
        case OPENING:
            if (el >= OPEN_MS) { state_ = OPEN; open_ = 1.f; schedule(now); }
            else open_ = easeOutQuad(el / OPEN_MS);
            break;
    }
}

// ----------------------------- SpeechSynth -----------------------------------
float SpeechSynth::update(uint32_t now, float dt) {
    if ((int32_t)(now - next_) >= 0) {
        if (randRange(0, 99) < 14) {          // pausa entre palabras
            target_ = 0.f;
            next_   = now + randRange(120, 260);
        } else {                              // nueva silaba
            target_ = frand(0.25f, 1.0f);
            next_   = now + randRange(70, 160);
        }
    }
    level_ = approach(level_, target_, 22.f, dt);
    return level_;
}

// ------------------------------- heartbeat -----------------------------------
float heartbeat(float t, float period) {
    float p  = fmodf(t, period) / period;
    float a  = (p - 0.06f) / 0.06f;
    float b  = (p - 0.26f) / 0.06f;
    return expf(-a * a) + 0.6f * expf(-b * b);
}

}  // namespace anim
