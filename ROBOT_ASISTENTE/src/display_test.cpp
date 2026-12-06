#include <Arduino.h>
#include "display_test.h"
#include "config.h"

using display::rgb;

namespace {

struct Step {
    const char* label;      // texto en pantalla
    const char* expect;     // lo que se deberia ver (por Serial)
    uint16_t    durationMs;
};

const Step STEPS[] = {
    { "ROJO",     "Pantalla ROJA con texto blanco",                         900 },
    { "VERDE",    "Pantalla VERDE con texto negro",                         900 },
    { "AZUL",     "Pantalla AZUL con texto blanco",                         900 },
    { "BLANCO",   "Pantalla BLANCA con texto negro",                        900 },
    { "NEGRO",    "Pantalla NEGRA con texto blanco",                        900 },
    { "BARRAS",   "8 barras: blanco amarillo cian verde magenta rojo azul negro", 1800 },
    { "DEGRADADO","Degradados R, G, B y gris de oscuro (izq) a claro (der)", 1800 },
    { "MARCO",    "Marco blanco de 1 px completo + esquinas R(sup-izq) G(sup-der) B(inf-izq) B/N(inf-der)", 3500 },
};
constexpr int STEP_COUNT = sizeof(STEPS) / sizeof(STEPS[0]);

void centerLabel(LGFX_Sprite& c, const char* txt, uint16_t fg) {
    c.setFont(&fonts::Font4);
    c.setTextSize(1);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(fg);
    c.drawString(txt, c.width() / 2, c.height() / 2);
}

}  // namespace

void DisplayTest::start(uint32_t now) {
    running_  = true;
    t0_       = now;
    lastStep_ = -1;
    Serial.println(F("\n[TEST] === Prueba de pantalla (ST7789) ==="));
}

bool DisplayTest::update(LGFX_Sprite& c, uint32_t now) {
    if (!running_) return false;

    // Paso actual segun el tiempo transcurrido
    uint32_t el = now - t0_, acc = 0;
    int step = -1;
    for (int i = 0; i < STEP_COUNT; ++i) {
        acc += STEPS[i].durationMs;
        if (el < acc) { step = i; break; }
    }
    if (step < 0) {
        running_ = false;
        Serial.println(F("[TEST] Fin de la prueba. Si algun color no coincide, ver README (seccion Verificar pantalla)."));
        return false;
    }
    if (step != lastStep_) {
        lastStep_ = step;
        Serial.printf("[TEST] %d/%d %-9s -> deberias ver: %s\n", step + 1, STEP_COUNT, STEPS[step].label, STEPS[step].expect);
    }

    const int W = c.width(), H = c.height();
    switch (step) {
        case 0: c.fillSprite(rgb(255, 0, 0));     centerLabel(c, "ROJO",   rgb(255, 255, 255)); break;
        case 1: c.fillSprite(rgb(0, 255, 0));     centerLabel(c, "VERDE",  rgb(0, 0, 0));       break;
        case 2: c.fillSprite(rgb(0, 0, 255));     centerLabel(c, "AZUL",   rgb(255, 255, 255)); break;
        case 3: c.fillSprite(rgb(255, 255, 255)); centerLabel(c, "BLANCO", rgb(0, 0, 0));       break;
        case 4: c.fillSprite(rgb(0, 0, 0));       centerLabel(c, "NEGRO",  rgb(255, 255, 255)); break;

        case 5: {  // barras de color estandar
            const uint16_t bars[8] = { rgb(255,255,255), rgb(255,255,0), rgb(0,255,255), rgb(0,255,0),
                                       rgb(255,0,255),   rgb(255,0,0),   rgb(0,0,255),   rgb(0,0,0) };
            for (int i = 0; i < 8; ++i) {
                int x0 = i * W / 8, x1 = (i + 1) * W / 8;
                c.fillRect(x0, 0, x1 - x0, H, bars[i]);
            }
            break;
        }

        case 6: {  // degradados (detecta problemas de profundidad de color)
            int bh = H / 4;
            for (int x = 0; x < W; ++x) {
                uint8_t v = (uint8_t)(x * 255 / (W - 1));
                c.drawFastVLine(x, 0 * bh, bh, rgb(v, 0, 0));
                c.drawFastVLine(x, 1 * bh, bh, rgb(0, v, 0));
                c.drawFastVLine(x, 2 * bh, bh, rgb(0, 0, v));
                c.drawFastVLine(x, 3 * bh, H - 3 * bh, rgb(v, v, v));
            }
            break;
        }

        case 7: {  // geometria: marco y esquinas -> verifica offsets y rotacion
            c.fillSprite(rgb(0, 0, 0));
            c.drawRect(0, 0, W, H, rgb(255, 255, 255));
            const int s = 14;
            c.fillRect(2, 2, s, s, rgb(255, 0, 0));                       // sup-izq ROJO
            c.fillRect(W - 2 - s, 2, s, s, rgb(0, 255, 0));               // sup-der VERDE
            c.fillRect(2, H - 2 - s, s, s, rgb(0, 0, 255));               // inf-izq AZUL
            c.fillRect(W - 2 - s, H - 2 - s, s, s, rgb(255, 255, 255));   // inf-der BLANCO
            c.drawLine(0, 0, W - 1, H - 1, rgb(60, 60, 60));
            c.drawLine(W - 1, 0, 0, H - 1, rgb(60, 60, 60));
            c.setFont(&fonts::Font2);
            c.setTextDatum(textdatum_t::middle_center);
            c.setTextColor(rgb(32, 224, 255), rgb(0, 0, 0));
            char buf[40];
            snprintf(buf, sizeof(buf), "ST7789  %dx%d", W, H);
            c.drawString(buf, W / 2, H / 2 - 10);
            snprintf(buf, sizeof(buf), "inv=%d  off=%d,%d", (int)display::invert(), TFT_OFFSET_X, TFT_OFFSET_Y);
            c.drawString(buf, W / 2, H / 2 + 10);
            c.setTextColor(rgb(32, 224, 255));
            break;
        }
    }
    return true;
}
