#pragma once
// =============================================================================
//  pins.h - Pinout FISICO CONFIRMADO. No modificar sin cambiar el cableado.
// =============================================================================
//
//   Pantalla  ->  ESP32-S3
//   GND       ->  GND
//   VCC       ->  3V3
//   SCL       ->  GPIO 12   (reloj SPI)
//   SDA       ->  GPIO 11   (datos SPI, MOSI)
//   RES       ->  GPIO 9    (reset)
//   DC        ->  GPIO 8    (dato/comando)
//   CS        ->  GPIO 10   (chip select)
//   BLK       ->  3V3       (retroiluminacion SIEMPRE encendida)
//
//  GPIO 10/11/12 son los pines IOMUX nativos de SPI2 (FSPI) del ESP32-S3,
//  por lo que el bus puede ir a alta velocidad sin pasar por la matriz GPIO.
//
//  NOTA: GPIO 13 NO se usa. BLK esta cableado a 3V3.
//  NOTA: GPIO 35, 36 y 37 los usa internamente la PSRAM octal del N16R8.
// =============================================================================

#define PIN_TFT_SCLK   12
#define PIN_TFT_MOSI   11
#define PIN_TFT_MISO   -1   // la pantalla no tiene MISO
#define PIN_TFT_CS     10
#define PIN_TFT_DC      8
#define PIN_TFT_RST     9
#define PIN_TFT_BL     -1   // BLK cableado a 3V3: sin control por software

// =============================================================================
//  Amplificador I2S MAX98357A
//   VIN  -> 5V        GND -> GND
//   BCLK -> GPIO 16   LRC/WS -> GPIO 17   DIN -> GPIO 18
//   SD   -> sin conectar (el amplificador queda siempre activo)
//   GAIN -> sin conectar (9 dB)
//  El firmware envia el audio mono duplicado en los canales L y R, asi que
//  suena igual sea cual sea el canal que seleccione el SD flotante.
// =============================================================================
#define PIN_I2S_BCLK   16
#define PIN_I2S_WS     17
#define PIN_I2S_DOUT   18

// =============================================================================
//  Microfono MAX9814 (analogico con AGC)
//   VDD  -> 3V3       GND  -> GND
//   OUT  -> GPIO 4    (ADC1 canal 3: funciona tambien con WiFi activo)
//   GAIN -> sin conectar (60 dB)    A/R -> sin conectar (AGC de fabrica)
//  La salida tiene un nivel de reposo de ~1.25 V; el firmware lo elimina.
//  Coloca el microfono lejos del altavoz y mirando hacia el nino.
// =============================================================================
#define PIN_MIC_OUT     4
