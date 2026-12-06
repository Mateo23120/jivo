#include "display.h"
#include "pins.h"
#include "config.h"

namespace {

// -----------------------------------------------------------------------------
// Configuracion LovyanGFX para el panel ST7789 135x240 en SPI2 (FSPI).
// -----------------------------------------------------------------------------
class LGFX_Robot : public lgfx::LGFX_Device {
    lgfx::Panel_ST7789 panel_;
    lgfx::Bus_SPI      bus_;

public:
    LGFX_Robot() {
        {
            auto cfg        = bus_.config();
            cfg.spi_host    = SPI2_HOST;          // FSPI: IOMUX en GPIO 10/11/12
            cfg.spi_mode    = 0;
            cfg.freq_write  = TFT_SPI_FREQ;
            cfg.freq_read   = 16000000;
            cfg.spi_3wire   = true;               // sin MISO
            cfg.use_lock    = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;    // transferencias por DMA
            cfg.pin_sclk    = PIN_TFT_SCLK;
            cfg.pin_mosi    = PIN_TFT_MOSI;
            cfg.pin_miso    = PIN_TFT_MISO;
            cfg.pin_dc      = PIN_TFT_DC;
            bus_.config(cfg);
            panel_.setBus(&bus_);
        }
        {
            auto cfg             = panel_.config();
            cfg.pin_cs           = PIN_TFT_CS;
            cfg.pin_rst          = PIN_TFT_RST;
            cfg.pin_busy         = -1;
            cfg.memory_width     = 240;           // memoria interna ST7789
            cfg.memory_height    = 320;
            cfg.panel_width      = TFT_PANEL_WIDTH;
            cfg.panel_height     = TFT_PANEL_HEIGHT;
            cfg.offset_x         = TFT_OFFSET_X;
            cfg.offset_y         = TFT_OFFSET_Y;
            cfg.offset_rotation  = 0;
            cfg.dummy_read_pixel = 16;
            cfg.dummy_read_bits  = 1;
            cfg.readable         = false;
            cfg.invert           = TFT_INVERT;
            cfg.rgb_order        = TFT_RGB_ORDER;
            cfg.dlen_16bit       = false;
            cfg.bus_shared       = false;
            panel_.config(cfg);
        }
        // BLK esta cableado a 3V3: no se configura retroiluminacion.
        setPanel(&panel_);
    }
};

LGFX_Robot  tft;
LGFX_Sprite fb(&tft);
bool        invertState = TFT_INVERT;
bool        fbPsram     = false;

}  // namespace

namespace display {

bool begin() {
    if (!tft.init()) return false;
    tft.setRotation(TFT_ROTATION);
    tft.fillScreen((uint16_t)0);

    fb.setColorDepth(16);
    // Primero RAM interna (DMA directo, mas rapido). Si no cabe, PSRAM.
    fb.setPsram(false);
    if (!fb.createSprite(tft.width(), tft.height())) {
        fb.setPsram(true);
        if (!fb.createSprite(tft.width(), tft.height())) return false;
        fbPsram = true;
    }
    fb.fillSprite((uint16_t)0);
    return true;
}

LGFX_Sprite& canvas() { return fb; }

void present() { fb.pushSprite(&tft, 0, 0); }

int width()  { return tft.width(); }
int height() { return tft.height(); }

void setInvert(bool on) {
    invertState = on;
    tft.invertDisplay(on);
}
bool invert() { return invertState; }

bool framebufferInPsram() { return fbPsram; }

}  // namespace display
