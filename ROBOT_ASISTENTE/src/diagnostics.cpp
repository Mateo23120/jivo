#include "diagnostics.h"

#include <esp_flash.h>
#include <esp_heap_caps.h>

namespace diagnostics {

void printReport(Print& out) {
    out.println(F("\n================ DIAGNOSTICO DE HARDWARE ================"));
    out.printf("Chip            : %s rev %d, %d nucleos @ %lu MHz\n",
               ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(),
               (unsigned long)ESP.getCpuFreqMHz());

    // Flash: tamano configurado en la cabecera vs tamano real (ID JEDEC)
    uint32_t cfgFlash = ESP.getFlashChipSize();
    uint32_t id = 0, realFlash = 0;
    if (esp_flash_read_id(nullptr, &id) == ESP_OK) realFlash = 1UL << (id & 0xFF);
    out.printf("Flash config.   : %lu MB @ %lu MHz\n", (unsigned long)(cfgFlash >> 20),
               (unsigned long)(ESP.getFlashChipSpeed() / 1000000));
    out.printf("Flash real      : %lu MB (JEDEC ID 0x%06lX)\n", (unsigned long)(realFlash >> 20), (unsigned long)id);
    if (realFlash && realFlash != cfgFlash)
        out.println(F("  ** AVISO: el tamano configurado no coincide con el chip real"));

    // PSRAM
    if (psramFound()) {
        out.printf("PSRAM           : OK  total %lu KB, libre %lu KB\n",
                   (unsigned long)(ESP.getPsramSize() / 1024), (unsigned long)(ESP.getFreePsram() / 1024));
        if (ESP.getPsramSize() < 7UL * 1024 * 1024)
            out.println(F("  ** AVISO: se esperaban ~8 MB de PSRAM (N16R8)"));
    } else {
        out.println(F("PSRAM           : NO DETECTADA  -> revisar board_build.arduino.memory_type = qio_opi"));
    }

    // RAM interna
    out.printf("RAM interna     : libre %lu KB, bloque max %lu KB\n",
               (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
               (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));

    if (psramFound()) psramSelfTest(out);
    out.println(F("=========================================================\n"));
}

bool psramSelfTest(Print& out, size_t bytes) {
    uint32_t* p = (uint32_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
        out.println(F("PSRAM test      : FALLO al reservar memoria"));
        return false;
    }
    const size_t n = bytes / sizeof(uint32_t);
    uint32_t t0 = micros();
    for (size_t i = 0; i < n; ++i) p[i] = (uint32_t)i * 2654435761UL ^ 0xA5A5A5A5UL;
    size_t errors = 0;
    for (size_t i = 0; i < n; ++i)
        if (p[i] != ((uint32_t)i * 2654435761UL ^ 0xA5A5A5A5UL)) ++errors;
    uint32_t us = micros() - t0;
    heap_caps_free(p);
    out.printf("PSRAM test      : %s  (%u KB escritos y verificados en %lu ms, %u errores)\n",
               errors ? "FALLO" : "OK", (unsigned)(bytes / 1024), (unsigned long)(us / 1000), (unsigned)errors);
    return errors == 0;
}

}  // namespace diagnostics
