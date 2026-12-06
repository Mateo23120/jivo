// Frases pregrabadas: mapea la particion "clips" (ver voice_clips.h).
#include "voice_clips.h"

#include <Arduino.h>
#include <esp_partition.h>
#include <string.h>

extern const audio::ClipEntry CLIP_TABLE[];
extern const size_t           CLIP_TABLE_N;
extern const uint32_t         CLIP_PACK_HASH;
extern const uint32_t         CLIP_PACK_SIZE;

namespace clips {

bool begin() {
    const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "clips");
    if (!p) { Serial.println(F("[VOZ] ERROR: no hay particion \"clips\" (tabla de particiones antigua)")); return false; }
    if (p->size < CLIP_PACK_SIZE) { Serial.println(F("[VOZ] ERROR: la particion \"clips\" es pequena")); return false; }

    const void* base = nullptr;
    esp_partition_mmap_handle_t h;
    const esp_err_t err = esp_partition_mmap(p, 0, CLIP_PACK_SIZE, ESP_PARTITION_MMAP_DATA, &base, &h);
    if (err != ESP_OK) { Serial.printf("[VOZ] ERROR al mapear las frases: %s\n", esp_err_to_name(err)); return false; }

    struct { char magic[4]; uint32_t version, count, hash; } hdr;
    memcpy(&hdr, base, sizeof(hdr));
    if (memcmp(hdr.magic, "JVCL", 4) || hdr.version != 1 || hdr.count != CLIP_TABLE_N || hdr.hash != CLIP_PACK_HASH) {
        esp_partition_munmap(h);   // los clips se quedan con count 0: silencio, nunca ruido
        Serial.printf("[VOZ] ERROR: las frases grabadas no son de este firmware (huella %08lx, se esperaba %08lx).\n"
                      "[VOZ]        Grabalas con: tools/subir_clips.ps1\n",
                      (unsigned long)hdr.hash, (unsigned long)CLIP_PACK_HASH);
        return false;
    }
    for (size_t i = 0; i < CLIP_TABLE_N; ++i) {
        CLIP_TABLE[i].clip->samples = (const int16_t*)((const uint8_t*)base + CLIP_TABLE[i].offset);
        CLIP_TABLE[i].clip->count   = CLIP_TABLE[i].count;
    }
    Serial.printf("[VOZ] %u frases listas (%.1f MB en la Flash)\n", (unsigned)CLIP_TABLE_N, CLIP_PACK_SIZE / 1048576.f);
    return true;   // el mapeo queda abierto mientras el robot este encendido
}

}  // namespace clips
