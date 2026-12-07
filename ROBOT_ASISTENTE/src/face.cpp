// =============================================================================
//  face.cpp - Motor del rostro animado.
//
//  Cada frame:
//    1. Recoge peticiones de otras tareas (expresion, niveles de audio...).
//    2. Interpola la forma actual hacia la de la expresion destino.
//    3. Actualiza parpadeo, mirada y animaciones propias de la expresion.
//    4. Dibuja todo en el framebuffer (RAM) y lo envia por SPI+DMA.
//
//  Los ojos se dibujan 100 % con primitivas (rectangulos redondeados,
//  elipses, triangulos, arcos): no se usa ninguna imagen.
// =============================================================================

#include "face.h"

#include <atomic>

#include "animations.h"
#include "config.h"
#include "display.h"
#include "display_test.h"

using namespace anim;

namespace {

// ------------------------- Peticiones entre tareas ---------------------------
std::atomic<int>      reqExpr{-1};
std::atomic<int>      publicExpr{IDLE};
std::atomic<float>    audioLevel{-1.f};
std::atomic<float>    mouthLevel{-1.f};
std::atomic<int>      speakMood{(int)face::Mood::NEUTRAL};
std::atomic<bool>     lookOverride{false};
std::atomic<float>    lookX{0.f};
std::atomic<float>    lookY{0.f};
std::atomic<bool>     reqTest{false};
std::atomic<bool>     testRunning{false};
std::atomic<bool>     reqInvert{false};
std::atomic<float>    statFps{0.f};
std::atomic<uint32_t> statFrameUs{0};
std::atomic<int>      netStatus{0};   // face::Net

TaskHandle_t taskHandle = nullptr;

constexpr uint16_t BLACK = 0x0000;

inline int32_t I(float v) { return (int32_t)lroundf(v); }

inline uint16_t col565(float r, float g, float b, float k = 1.f) {
    k = clamp01(k);
    auto c8 = [k](float v) -> uint8_t {
        v *= k;
        return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
    };
    return display::rgb(c8(r), c8(g), c8(b));
}

void approachShape(FaceShape& a, const FaceShape& b, float rate, float dt) {
    a.eyeW    = approach(a.eyeW,    b.eyeW,    rate, dt);
    a.eyeH    = approach(a.eyeH,    b.eyeH,    rate, dt);
    a.radius  = approach(a.radius,  b.radius,  rate, dt);
    a.lidIn   = approach(a.lidIn,   b.lidIn,   rate, dt);
    a.lidOut  = approach(a.lidOut,  b.lidOut,  rate, dt);
    a.lidBot  = approach(a.lidBot,  b.lidBot,  rate, dt);
    a.offY    = approach(a.offY,    b.offY,    rate, dt);
    a.spacing = approach(a.spacing, b.spacing, rate, dt);
    a.heart   = approach(a.heart,   b.heart,   rate, dt);
    a.sleep   = approach(a.sleep,   b.sleep,   rate, dt);
    a.glint   = approach(a.glint,   b.glint,   rate, dt);
    a.r       = approach(a.r,       b.r,       rate * 0.8f, dt);
    a.g       = approach(a.g,       b.g,       rate * 0.8f, dt);
    a.b       = approach(a.b,       b.b,       rate * 0.8f, dt);
}

// =============================================================================
class FaceEngine {
public:
    void init(uint32_t now) {
        cur_       = IDLE;
        exprStart_ = now;
        s_         = expressionDef(IDLE).shape;
        const auto& d = expressionDef(IDLE);
        blink_.configure(now, d.blink, d.blinkMin, d.blinkMax);
    }

    void frame(LGFX_Sprite& c, uint32_t now, float dt);

private:
    void applyRequest(uint32_t now);
    void updateGaze(const ExpressionDef& d, uint32_t now, float dt, float t);
    void drawEyeUnit(LGFX_Sprite& c, float cx, float cy, float scale, bool isLeft,
                     uint16_t col, uint16_t glintCol, float beat);
    void drawOverlays(LGFX_Sprite& c, uint32_t now, float dt, float t, float time,
                      float lx, float rx, float baseY, uint16_t eyeCol);

    static void drawEye(LGFX_Sprite& c, float cx, float cy, float w, float h, float r,
                        float lidIn, float lidOut, float lidBot, bool isLeft,
                        uint16_t col, float glint, uint16_t glintCol);
    static void drawClosedEye(LGFX_Sprite& c, float cx, float cy, float w, uint16_t col);
    static void drawHeart(LGFX_Sprite& c, float cx, float cy, float s, uint16_t col);
    static void drawTear(LGFX_Sprite& c, float x, float y, float k, uint16_t col);
    void drawNetIcon(LGFX_Sprite& c, uint32_t now);

    face::Net netShown_ = face::Net::HIDDEN;
    uint32_t  netSince_ = 0;

    Expression  cur_       = IDLE;
    uint32_t    exprStart_ = 0;
    FaceShape   s_{};
    Blinker     blink_;
    SpeechSynth speech_;

    float    gx_ = 0, gy_ = 0, gtx_ = 0, gty_ = 0;
    uint32_t gazeNext_ = 0;

    float scaleL_ = 1, scaleR_ = 1, bounce_ = 0;
    float mouth_  = 0;
    float bars_[5] = {0, 0, 0, 0, 0};

    // --- Animacion al hablar ---
    float    prevMouth_   = 0;     // para detectar el inicio de cada silaba
    float    emph_        = 0;     // "enfasis" 0..1: ojos se aprietan y suben un poco
    float    round_       = 0.3f;  // forma de la boca: 0 = ancha ("a/e"), 1 = redonda ("o/u")
    float    roundT_      = 0.3f;
    uint32_t pauseMs_     = 0;     // inicio del silencio actual
    bool     pauseBlink_  = false; // ya parpadeo en esta pausa
    float    squashY_     = 1.f;   // escala vertical de los ojos por enfasis

    FaceShape speakingTarget(const FaceShape& base) const;
};

// Ojos de SPEAKING segun el tono (Mood) de la frase.
FaceShape FaceEngine::speakingTarget(const FaceShape& base) const {
    FaceShape t = base;
    switch ((face::Mood)speakMood.load()) {
        case face::Mood::HAPPY:
            t.lidBot = 0.36f; t.r = 90; t.g = 236; t.b = 255; t.glint = 0.5f;
            break;
        case face::Mood::EXCITED:
            t.eyeW *= 1.08f; t.eyeH *= 1.14f; t.radius += 4; t.lidBot = 0.12f;
            t.r = 110; t.g = 240; t.b = 255;
            break;
        case face::Mood::CURIOUS:
            t.eyeH *= 1.06f; t.lidBot = 0.f;
            break;
        case face::Mood::CARING:
            t.lidBot = 0.28f; t.r = 170; t.g = 170; t.b = 255;
            break;
        case face::Mood::CALM:
            t.lidIn = 0.14f; t.lidOut = 0.14f; t.lidBot = 0.12f; t.r = 40; t.g = 190; t.b = 230;
            break;
        default: break;
    }
    return t;
}

// ----------------------------------------------------------------------------
void FaceEngine::applyRequest(uint32_t now) {
    int r = reqExpr.exchange(-1);
    if (r < 0 || r >= EXPRESSION_COUNT || r == cur_) return;

    Expression prev = cur_;
    cur_       = (Expression)r;
    exprStart_ = now;
    gazeNext_  = now;
    const auto& d = expressionDef(cur_);
    blink_.configure(now, d.blink, d.blinkMin, d.blinkMax);

    // Un parpadeo al cambiar de expresion hace la transicion mas natural.
    bool natural = cur_ != SLEEPING && cur_ != LOVE && cur_ != SURPRISED && prev != SLEEPING;
    if (natural) blink_.trigger(now);
    publicExpr = r;
}

// ----------------------------------------------------------------------------
void FaceEngine::updateGaze(const ExpressionDef& d, uint32_t now, float dt, float t) {
    float tx = gtx_, ty = gty_, rate = 12.f;
    const bool due = (int32_t)(now - gazeNext_) >= 0;

    if (lookOverride.load()) {
        tx = lookX.load(); ty = lookY.load(); rate = 10.f;
    } else {
        switch (d.gaze) {
            case GazeMode::WANDER:
                if (due) {
                    if (esp_random() % 100 < 30) { gtx_ = 0; gty_ = 0; }
                    else { gtx_ = frand(-1, 1) * d.gazeRange; gty_ = frand(-1, 1) * d.gazeRange * 0.7f; }
                    gazeNext_ = now + 900 + esp_random() % 2300;
                }
                tx = gtx_; ty = gty_; rate = 14.f;   // movimiento sacadico rapido
                break;
            case GazeMode::CENTER:
                if (due) {
                    gtx_ = frand(-1, 1) * d.gazeRange * 0.8f;
                    gty_ = frand(-1, 1) * d.gazeRange * 0.6f;
                    gazeNext_ = now + 1500 + esp_random() % 1500;
                }
                tx = gtx_; ty = gty_; rate = 10.f;
                break;
            case GazeMode::FOCUS:
                if (due) {
                    gtx_ = frand(-1, 1) * d.gazeRange;
                    gty_ = -0.15f + frand(-1, 1) * d.gazeRange * 0.5f;
                    gazeNext_ = now + 600 + esp_random() % 800;
                }
                tx = gtx_; ty = gty_; rate = 12.f;
                break;
            case GazeMode::THINK:
                tx = d.gazeRange * sinf(t * 1.1f);
                ty = -0.75f + 0.08f * sinf(t * 2.3f);
                rate = 6.f;
                break;
            case GazeMode::DOWN:
                if (due) {
                    gtx_ = frand(-1, 1) * d.gazeRange;
                    gazeNext_ = now + 1800 + esp_random() % 2000;
                }
                tx = gtx_; ty = 0.6f; rate = 5.f;
                break;
            case GazeMode::SCAN:
                tx = d.gazeRange * sinf(t * 1.7f);
                ty = -0.3f;
                rate = 7.f;
                break;
            case GazeMode::CONFUSED:
                if (due) {
                    gtx_ = (gtx_ > 0 ? -1.f : 1.f) * d.gazeRange;
                    gazeNext_ = now + 700 + esp_random() % 700;
                }
                tx = gtx_; ty = -0.2f; rate = 9.f;
                break;
        }
    }
    tx = fmaxf(-1.f, fminf(1.f, tx));
    ty = fmaxf(-1.f, fminf(1.f, ty));
    gx_ = approach(gx_, tx, rate, dt);
    gy_ = approach(gy_, ty, rate, dt);
}

// ----------------------------------------------------------------------------
void FaceEngine::frame(LGFX_Sprite& c, uint32_t now, float dt) {
    applyRequest(now);
    const ExpressionDef& d = expressionDef(cur_);
    const float t    = (now - exprStart_) * 0.001f;   // segundos en esta expresion
    const float time = now * 0.001f;                  // tiempo global

    if (cur_ == SPEAKING) approachShape(s_, speakingTarget(d.shape), d.morphRate, dt);
    else                  approachShape(s_, d.shape, d.morphRate, dt);
    blink_.update(now);
    updateGaze(d, now, dt, t);

    // --- Animacion mientras habla: sigue el ritmo de la voz ---
    if (cur_ == SPEAKING) {
        // Inicio de silaba (la boca se abre de golpe): enfasis + nueva forma de boca
        if (mouth_ - prevMouth_ > 0.10f && mouth_ > 0.35f) {
            emph_  = fminf(1.f, emph_ + 0.6f * mouth_);
            roundT_ = frand(0.f, 1.f);
        }
        // Pausa entre palabras: a veces parpadea (como hacemos al hablar)
        if (mouth_ < 0.08f) {
            if (!pauseMs_) pauseMs_ = now;
            if (!pauseBlink_ && now - pauseMs_ > 160) {
                pauseBlink_ = true;
                if (esp_random() % 100 < 35) blink_.trigger(now);
            }
        } else if (mouth_ > 0.2f) {
            pauseMs_ = 0; pauseBlink_ = false;
        }
    } else {
        roundT_ = 0.3f;
    }
    prevMouth_ = mouth_;
    emph_   = approach(emph_, 0.f, 7.f, dt);
    round_  = approach(round_, roundT_, 14.f, dt);
    squashY_ = 1.f - 0.07f * emph_;

    // --- Dinamica propia de cada expresion ---
    float tBounce = 0, tSL = 1, tSR = 1, beat = 1, pop = 1;
    switch (cur_) {
        case IDLE:      tBounce = sinf(time * 1.6f) * 1.2f;                      break;  // respiracion
        case HAPPY:     tBounce = -fabsf(sinf(t * 5.0f)) * 4.f;                  break;  // saltitos
        case LISTENING: {
            float a = fmaxf(0.f, audioLevel.load());
            tSL = 1.06f + 0.05f * a;  tSR = 0.95f + 0.05f * a;                           // cabeza ladeada
            tBounce = sinf(time * 2.4f) * 1.2f;
            break;
        }
        case THINKING:  tBounce = 0;                                              break;
        case SPEAKING: {
            const auto mood = (face::Mood)speakMood.load();
            const float k = mood == face::Mood::EXCITED ? 4.5f : (mood == face::Mood::CALM ? 1.f : 2.5f);
            tBounce = -mouth_ * k - emph_ * 2.f;                       // la cabeza acompana la voz
            if (mood == face::Mood::CURIOUS) { tSL = 1.07f; tSR = 0.94f; } // pregunta: ladeada
            break;
        }
        case SURPRISED: pop = 0.82f + 0.18f * easeOutBack(clamp01(t / 0.35f));   break;
        case SLEEPING:  tBounce = sinf(time * 1.0f) * 2.5f;                       break;
        case SAD:       tBounce = sinf(time * 0.9f) * 1.0f;                       break;
        case LOVE:      tBounce = sinf(time * 1.3f) * 1.5f; beat = 1.f + 0.12f * heartbeat(time); break;
        case ERROR:     tSR = 0.78f; tBounce = sinf(time * 1.4f) * 1.2f;          break;  // ojos asimetricos
        case CONFUSED:  tSL = 1.06f; tSR = 0.86f; tBounce = sinf(time * 1.4f) * 1.2f; break;  // cabeza ladeada
        case CELEBRATE:                                                                  // saltos de alegria
            tBounce = -fabsf(sinf(t * 6.5f)) * 7.f;
            pop = 0.85f + 0.15f * easeOutBack(clamp01(t / 0.3f));
            break;
        case CONNECTING: tBounce = sinf(time * 2.0f) * 1.0f;                     break;
        default: break;
    }
    bounce_ = approach(bounce_, tBounce, 25.f, dt);
    scaleL_ = approach(scaleL_, tSL, 10.f, dt);
    scaleR_ = approach(scaleR_, tSR, 10.f, dt);

    const float W  = c.width(), H = c.height();
    const float CX = W * 0.5f, CY = H * 0.44f;

    // Perspectiva: el ojo hacia el que se mira se ve un poco mas grande.
    const float persp = 0.07f * gx_;
    const float sl = scaleL_ * pop * (1.f - persp);
    const float sr = scaleR_ * pop * (1.f + persp);

    const float ox    = gx_ * 20.f;
    const float oy    = gy_ * 14.f;
    const float baseY = CY + s_.offY + bounce_ + oy;
    const float lx    = CX - s_.spacing * 0.5f + ox;
    const float rx    = CX + s_.spacing * 0.5f + ox;

    const uint16_t eyeCol   = col565(s_.r, s_.g, s_.b);
    const float    gk       = 0.85f * s_.glint;
    const uint16_t glintCol = col565(lerp(s_.r, 255, gk), lerp(s_.g, 255, gk), lerp(s_.b, 255, gk));

    c.fillSprite(BLACK);
    drawEyeUnit(c, lx, baseY, sl, true,  eyeCol, glintCol, beat);
    drawEyeUnit(c, rx, baseY, sr, false, eyeCol, glintCol, beat);
    drawOverlays(c, now, dt, t, time, lx, rx, baseY, eyeCol);
}

// ----------------------------------------------------------------------------
void FaceEngine::drawEyeUnit(LGFX_Sprite& c, float cx, float cy, float scale, bool isLeft,
                             uint16_t col, uint16_t glintCol, float beat) {
    const float open = blink_.openness();
    const float eyeK = 1.f - s_.heart;   // el ojo "encoge" mientras aparece el corazon

    if (eyeK > 0.03f) {
        const float w     = s_.eyeW * scale * eyeK;
        const float fullH = s_.eyeH * scale * eyeK * squashY_;
        if (s_.sleep > 0.5f) {
            drawClosedEye(c, cx, cy, w, col);
        } else {
            const float h   = fmaxf(fullH * open, 3.f);
            const float ecy = cy + (fullH - h) * 0.25f;   // el parpado baja desde arriba
            drawEye(c, cx, ecy, w, h, s_.radius * scale * eyeK,
                    s_.lidIn, s_.lidOut, s_.lidBot, isLeft, col, s_.glint, glintCol);
        }
    }
    if (s_.heart > 0.03f) {
        const float hs = 66.f * scale * s_.heart * beat;
        drawHeart(c, cx, cy, hs, col);
        if (hs > 20) c.fillCircle(I(cx - hs * 0.33f), I(cy - hs * 0.22f), I(hs * 0.07f), col565(255, 220, 240));
    }
}

void FaceEngine::drawEye(LGFX_Sprite& c, float cx, float cy, float w, float h, float r,
                         float lidIn, float lidOut, float lidBot, bool isLeft,
                         uint16_t col, float glint, uint16_t glintCol) {
    if (w < 2 || h < 2) return;
    const float x  = cx - w * 0.5f;
    const float y  = cy - h * 0.5f;
    const float rr = fminf(r, fminf(w, h) * 0.5f);

    c.fillRoundRect(I(x), I(y), I(w), I(h), I(rr), col);

    // Brillo (luz desde arriba a la izquierda, igual en ambos ojos)
    if (glint > 0.05f && h > 18.f) {
        const float gr = w * 0.10f;
        c.fillCircle(I(cx - w * 0.20f), I(cy - h * 0.22f), I(gr), glintCol);
        c.fillCircle(I(cx - w * 0.02f), I(cy - h * 0.30f), I(gr * 0.45f), glintCol);
    }

    // Parpado superior inclinado (pensativo / triste / error)
    if (lidIn > 0.01f || lidOut > 0.01f) {
        const float yIn  = y + h * lidIn;
        const float yOut = y + h * lidOut;
        const float yL   = isLeft ? yOut : yIn;   // ojo izquierdo: el exterior es el lado izquierdo
        const float yR   = isLeft ? yIn  : yOut;
        const float x0 = x - 2, x1 = x + w + 2, yt = y - 2;
        c.fillTriangle(I(x0), I(yt), I(x1), I(yt), I(x1), I(yR), BLACK);
        c.fillTriangle(I(x0), I(yt), I(x1), I(yR), I(x0), I(yL), BLACK);
    }

    // Corte inferior en arco -> ojo sonriente "^"
    if (lidBot > 0.01f) {
        const float ry  = h * 0.75f;
        const float rxE = w * 0.72f;
        const float ecy = y + h - h * lidBot + ry;
        c.fillEllipse(I(cx), I(ecy), I(rxE), I(ry), BLACK);
    }
}

void FaceEngine::drawClosedEye(LGFX_Sprite& c, float cx, float cy, float w, uint16_t col) {
    // Arco "‿" de ojo dormido
    const float r1 = w * 0.5f, r0 = r1 - 5.f;
    const float acy = cy + 4.f - r1;
    c.fillArc(I(cx), I(acy), I(r0), I(r1), 30.f, 150.f, col);
    const float rm = (r0 + r1) * 0.5f;
    const float ex = rm * 0.866f, ey = rm * 0.5f;   // cos/sin 30
    c.fillCircle(I(cx - ex), I(acy + ey), 2, col);
    c.fillCircle(I(cx + ex), I(acy + ey), 2, col);
}

void FaceEngine::drawHeart(LGFX_Sprite& c, float cx, float cy, float s, uint16_t col) {
    if (s < 3) return;
    const float r = s * 0.30f;
    c.fillCircle(I(cx - s * 0.27f), I(cy - s * 0.12f), I(r), col);
    c.fillCircle(I(cx + s * 0.27f), I(cy - s * 0.12f), I(r), col);
    c.fillTriangle(I(cx - s * 0.555f), I(cy - s * 0.02f),
                   I(cx + s * 0.555f), I(cy - s * 0.02f),
                   I(cx),              I(cy + s * 0.55f), col);
}

void FaceEngine::drawTear(LGFX_Sprite& c, float x, float y, float k, uint16_t col) {
    if (k < 0.05f) return;
    c.fillCircle(I(x), I(y), I(4.f * k), col);
    c.fillTriangle(I(x - 3.6f * k), I(y - 1.5f * k), I(x + 3.6f * k), I(y - 1.5f * k), I(x), I(y - 10.f * k), col);
}

// ----------------------------------------------------------------------------
void FaceEngine::drawOverlays(LGFX_Sprite& c, uint32_t now, float dt, float t, float time,
                              float lx, float rx, float baseY, uint16_t eyeCol) {
    const float W = c.width(), H = c.height(), CX = W * 0.5f;
    const float ov = clamp01(t / 0.4f);   // aparicion suave de los elementos

    switch (cur_) {
        case HAPPY:
        case LOVE: {   // mejillas sonrosadas
            const uint16_t blush = col565(255, 90, 140, 0.45f * ov);
            c.fillEllipse(I(lx - 22), I(baseY + 30), 11, 5, blush);
            c.fillEllipse(I(rx + 22), I(baseY + 30), 11, 5, blush);
            if (cur_ == LOVE) {   // corazoncitos que suben entre los ojos
                for (int i = 0; i < 2; ++i) {
                    float p = fmodf(time / 2.6f + i * 0.5f, 1.f);
                    float a = p < 0.15f ? p / 0.15f : 1.f - (p - 0.15f) / 0.85f;
                    drawHeart(c, CX + sinf(p * 9.f + i) * 5.f, H - 8.f - p * 95.f, 9.f + 5.f * p,
                              col565(255, 150, 205, a * ov));
                }
            }
            break;
        }

        case LISTENING: {   // barras de sonido
            static const float k[5] = {0.55f, 0.8f, 1.f, 0.8f, 0.55f};
            const float ext = audioLevel.load();
            for (int i = 0; i < 5; ++i) {
                float tgt = ext >= 0 ? clamp01(ext) * k[i]
                                     : 0.18f + 0.16f * sinf(time * 5.2f + i * 1.1f);
                bars_[i] = approach(bars_[i], tgt, 18.f, dt);
                float h = (4.f + 20.f * bars_[i]) * ov;
                c.fillRoundRect(I(CX + (i - 2) * 11.f - 3), I(H - 18.f - h * 0.5f), 6, I(fmaxf(h, 2)), 3,
                                col565(s_.r, s_.g, s_.b, 0.75f));
            }
            break;
        }

        case THINKING: {   // puntos suspensivos ondulantes
            for (int i = 0; i < 3; ++i) {
                float lift = fmaxf(0.f, sinf(time * 5.f - i * 0.9f));
                c.fillCircle(I(CX - 14.f + i * 14.f), I(H - 17.f - lift * 5.f), 4,
                             col565(s_.r, s_.g, s_.b, (0.45f + 0.55f * lift) * ov));
            }
            break;
        }

        case SPEAKING: {   // boca animada
            const float ext = mouthLevel.load();
            const float tgt = ext >= 0 ? clamp01(ext) : speech_.update(now, dt);
            mouth_ = approach(mouth_, tgt, 25.f, dt);
            const float my = H - 22.f + bounce_ * 0.5f;
            if (mouth_ < 0.12f) {
                // Boca cerrada: sonrisa pequena "‿"
                const float r1 = 13.f * ov, r0 = r1 - 3.5f;
                if (r0 > 1) {
                    c.fillArc(I(CX), I(my - r1 + 3.f), I(r0), I(r1), 35.f, 145.f, eyeCol);
                    const float ex = (r0 + r1) * 0.5f * 0.819f, ey = (r0 + r1) * 0.5f * 0.574f;   // cos/sin 35
                    c.fillCircle(I(CX - ex), I(my - r1 + 3.f + ey), 1, eyeCol);
                    c.fillCircle(I(CX + ex), I(my - r1 + 3.f + ey), 1, eyeCol);
                }
            } else {
                // Boca abierta: ancha ("a/e") o redonda ("o/u") segun la silaba
                const float lv = mouth_;
                const float mw = (16.f + 18.f * lv * (1.f - 0.45f * round_)) * ov;
                const float mh = 5.f + 15.f * lv * (0.8f + 0.35f * round_);
                const float x0 = CX - mw * 0.5f, y0 = my - mh * 0.5f;
                c.fillRoundRect(I(x0), I(y0), I(mw), I(mh), I(fminf(mw, mh) * 0.5f), eyeCol);
                // Interior oscuro y lengua rosada cuando abre bastante
                if (mh > 10.f && mw > 12.f) {
                    const float iw = mw - 5.f, ih = mh - 5.f;
                    c.fillRoundRect(I(CX - iw * 0.5f), I(my - ih * 0.5f), I(iw), I(ih),
                                    I(fminf(iw, ih) * 0.5f), col565(10, 30, 45));
                    c.fillEllipse(I(CX), I(my + ih * 0.28f), I(iw * 0.32f), I(fmaxf(2.f, ih * 0.18f)),
                                  col565(255, 110, 150));
                }
            }
            break;
        }

        case SURPRISED: {   // boquita en "o"
            const float r = 8.f * easeOutBack(ov);
            c.fillCircle(I(CX), I(H - 18.f), I(r), eyeCol);
            c.fillCircle(I(CX), I(H - 18.f), I(r * 0.55f), BLACK);
            break;
        }

        case SLEEPING: {   // z z z flotando
            c.setFont(&fonts::Font4);
            c.setTextDatum(textdatum_t::middle_center);
            for (int i = 0; i < 3; ++i) {
                float p = fmodf(time / 3.3f + i / 3.f, 1.f);
                float a = p < 0.15f ? p / 0.15f : (1.f - p) / 0.85f;
                c.setTextSize(0.55f + p * 0.7f);
                c.setTextColor(col565(110, 190, 230, a * ov));
                c.drawString("z", I(CX + 72.f + p * 26.f), I(H * 0.44f - 6.f - p * 44.f));
            }
            c.setTextSize(1);
            break;
        }

        case SAD: {   // lagrimita que cae despacio (cada 3.6 s)
            if (t < 0.8f) break;
            float p = fmodf(t - 0.8f, 3.6f) / 3.6f;
            float k = 1.f, y0 = baseY + s_.eyeH * 0.5f + 4.f, y = y0;
            if (p < 0.25f) k = p / 0.25f;
            else           y = y0 + easeInQuad((p - 0.25f) / 0.75f) * 26.f;
            float a = p > 0.75f ? 1.f - (p - 0.75f) / 0.25f : 1.f;
            drawTear(c, lx - s_.eyeW * 0.30f, y, k, col565(120, 200, 255, a));
            break;
        }

        case ERROR: {   // signo "?" amable flotando
            c.setFont(&fonts::Font4);
            c.setTextSize(1);
            c.setTextDatum(textdatum_t::middle_center);
            c.setTextColor(col565(s_.r, s_.g, s_.b, ov));
            c.drawString("?", I(W - 20.f), I(26.f + sinf(time * 3.f) * 3.f));
            break;
        }

        case CONFUSED: {   // "?" que se balancea sobre el ojo pequeno y boca ondulada
            c.setFont(&fonts::Font4);
            c.setTextSize(1.f + 0.1f * easeOutBack(ov));
            c.setTextDatum(textdatum_t::middle_center);
            c.setTextColor(col565(s_.r, s_.g, s_.b, ov));
            c.drawString("?", I(rx + 34.f + sinf(time * 2.2f) * 4.f), I(baseY - 40.f + fabsf(sinf(time * 2.2f)) * -3.f));
            c.setTextSize(1);
            for (float x = -14.f; x <= 14.f; x += 2.f) {
                const float y = H - 18.f + sinf(x * 0.42f + time * 3.f) * 2.5f;
                c.fillCircle(I(CX + x), I(y), 2, col565(s_.r, s_.g, s_.b, ov));
            }
            break;
        }

        case CELEBRATE: {   // confeti que cae, mejillas y sonrisa grande
            static const uint8_t PAL[5][3] = {{255, 92, 170}, {255, 210, 60}, {90, 236, 255}, {140, 255, 120}, {190, 140, 255}};
            for (int i = 0; i < 16; ++i) {
                const float h1 = fmodf(fabsf(sinf(i * 12.9898f) * 43758.5453f), 1.f);   // aleatorio fijo por pieza
                const float h2 = fmodf(fabsf(sinf(i * 78.233f) * 12543.123f), 1.f);
                const float p  = fmodf(t * (0.35f + 0.3f * h2) + h1, 1.f);
                const float x  = 6.f + h1 * (W - 12.f) + sinf(t * 3.f + i) * 6.f;
                const float y  = -8.f + p * (H + 16.f);
                const float spin = fabsf(sinf(t * 7.f + i * 1.7f));               // giro: cambia de ancho
                const uint8_t* k = PAL[i % 5];
                c.fillRect(I(x), I(y), I(1.f + 4.f * spin), 5, col565(k[0], k[1], k[2], ov));
            }
            const uint16_t blush = col565(255, 90, 140, 0.45f * ov);
            c.fillEllipse(I(lx - 24), I(baseY + 30), 11, 5, blush);
            c.fillEllipse(I(rx + 24), I(baseY + 30), 11, 5, blush);
            const float mw = 34.f * easeOutBack(ov), mh = 16.f, my = H - 26.f + bounce_ * 0.5f;
            if (mw > 4) {   // sonrisa abierta en "D" tumbada
                c.fillEllipse(I(CX), I(my), I(mw * 0.5f), I(mh * 0.5f), eyeCol);
                c.fillRect(I(CX - mw * 0.5f - 1), I(my - mh * 0.5f - 1), I(mw + 2), I(mh * 0.5f + 1), BLACK);
                c.fillEllipse(I(CX), I(my + 2), I(mw * 0.30f), I(mh * 0.22f), col565(255, 110, 150));
            }
            break;
        }

        case CONNECTING: {   // WiFi grande abajo: las ondas se llenan una a una
            const float cx = CX, cy = H - 6.f;
            const int lit = (now / 300) % 4;
            const uint16_t on = col565(s_.r, s_.g, s_.b, ov), off = col565(s_.r, s_.g, s_.b, 0.2f * ov);
            c.fillCircle(I(cx), I(cy - 2.f), 3, on);
            for (int i = 0; i < 3; ++i) {
                const float r0 = 7.f + i * 6.f;
                c.fillArc(I(cx), I(cy), I(r0), I(r0 + 3.f), 225.f, 315.f, i < lit ? on : off);
            }
            break;
        }

        default: break;
    }
    if (cur_ != CONNECTING) drawNetIcon(c, now);   // CONNECTING ya lo muestra en grande
}

// ----------------------------------------------------------------------------
// Indicador de conexion (esquina superior izquierda). Conectado y con IA: solo
// aparece 3 s al conectarse; los problemas se quedan visibles.
void FaceEngine::drawNetIcon(LGFX_Sprite& c, uint32_t now) {
    const auto st = (face::Net)netStatus.load();
    if (st != netShown_) { netShown_ = st; netSince_ = now; }
    if (st == face::Net::HIDDEN) return;
    const uint32_t el = now - netSince_;
    float a = cur_ == SLEEPING ? 0.45f : 0.9f;
    if (st == face::Net::ONLINE) {
        if (el > 3000) return;
        if (el > 2000) a *= 1.f - (el - 2000) / 1000.f;
    }
    const bool amber = st == face::Net::OFFLINE;
    const float r = amber ? 255 : 32, g = amber ? 176 : 224, b = amber ? 48 : 255;
    const int cx = 14, cy = 22;
    int lit = 3;
    if (st == face::Net::CONNECTING) lit = (now / 350) % 4;              // las ondas se llenan una a una
    c.fillCircle(cx, cy - 1, 2, col565(r, g, b, a));
    for (int i = 0; i < 3; ++i) {
        const int r0 = 4 + i * 4;
        c.fillArc(cx, cy, r0, r0 + 2, 225.f, 315.f, col565(r, g, b, a * (i < lit ? 1.f : 0.25f)));
    }
    if (st == face::Net::OFFLINE) {   // tachado
        c.drawLine(cx - 9, cy - 14, cx + 9, cy + 2, col565(r, g, b, a));
        c.drawLine(cx - 8, cy - 14, cx + 10, cy + 2, col565(r, g, b, a));
    }
    if (st == face::Net::NO_AI) c.fillCircle(cx + 11, cy - 2, 3, col565(255, 176, 48, a));   // hay WiFi, la IA no responde
    if (st == face::Net::PORTAL) {
        c.setFont(&fonts::Font0);
        c.setTextSize(1);
        c.setTextDatum(textdatum_t::middle_left);
        c.setTextColor(col565(220, 240, 255, a));
        c.drawString("WiFi: Jivo-Config", cx + 14, cy - 6);
    }
}

// =============================================================================
FaceEngine  engine;
DisplayTest dtest;

void renderTask(void*) {
    TickType_t period = pdMS_TO_TICKS(1000 / FACE_FPS);
    if (period == 0) period = 1;
    TickType_t last   = xTaskGetTickCount();
    uint32_t   prevUs = micros();
    uint32_t   fpsT0  = millis();
    uint32_t   frames = 0;
    uint64_t   workUs = 0;

    engine.init(millis());

    for (;;) {
        const uint32_t t0 = micros();
        float dt = (t0 - prevUs) * 1e-6f;
        prevUs = t0;
        if (dt > 0.1f) dt = 0.1f;
        if (dt <= 0.f) dt = 0.001f;
        const uint32_t now = millis();

        if (reqInvert.exchange(false)) display::setInvert(!display::invert());
        if (reqTest.exchange(false)) dtest.start(now);

        LGFX_Sprite& c = display::canvas();
        if (dtest.running() && dtest.update(c, now)) {
            // dibujado el paso de la prueba
        } else {
            testRunning = false;
            engine.frame(c, now, dt);
        }
        display::present();

        workUs += micros() - t0;
        ++frames;
        if (now - fpsT0 >= 1000) {
            statFps     = frames * 1000.f / (float)(now - fpsT0);
            statFrameUs = (uint32_t)(workUs / frames);
            frames = 0; workUs = 0; fpsT0 = now;
        }
        vTaskDelayUntil(&last, period);   // ritmo fijo, cede la CPU al resto
    }
}

}  // namespace

// =============================================================================
namespace face {

bool begin() {
    if (taskHandle) return true;
    if (!display::begin()) return false;
    BaseType_t ok = xTaskCreatePinnedToCore(renderTask, "face", FACE_TASK_STACK, nullptr,
                                            FACE_TASK_PRIORITY, &taskHandle, FACE_TASK_CORE);
    return ok == pdPASS;
}

void setExpression(Expression e) {
    if (e < EXPRESSION_COUNT) reqExpr = (int)e;
}

Expression getExpression() {
    int pending = reqExpr.load();
    return (Expression)(pending >= 0 ? pending : publicExpr.load());
}

void setAudioLevel(float level) { audioLevel = level; }
void setMouthLevel(float level) { mouthLevel = level; }
void setSpeakingMood(Mood m)    { speakMood = (int)m; }
void setNetStatus(Net n)        { netStatus = (int)n; }

void lookAt(float x, float y) {
    lookX = x; lookY = y;
    lookOverride = true;
}
void clearLook() { lookOverride = false; }

void runDisplayTest() {
    reqTest     = true;   // este orden evita una carrera con la tarea de render
    testRunning = true;
}
bool isTestRunning() { return testRunning.load(); }

void toggleInvert() { reqInvert = true; }

float    fps()         { return statFps.load(); }
uint32_t frameTimeUs() { return statFrameUs.load(); }

}  // namespace face
