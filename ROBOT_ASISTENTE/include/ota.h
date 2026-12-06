#pragma once
// =============================================================================
//  ota.h - Actualizar el firmware por WiFi (sin cable) y volver atras si falla.
//
//  - Desde el PC: tools/subir_ota.ps1 (ArduinoOTA, red local, con contrasena
//    JIVO_OTA_PASSWORD de secrets.h). Sin contrasena, la OTA queda apagada.
//  - El firmware nuevo se graba en la otra copia (app0/app1) y arranca "a
//    prueba": si se reinicia o se cuelga antes de 60 s funcionando, el
//    bootloader vuelve SOLO al firmware anterior.
//  - Las frases (particion "clips") no se tocan: van por cable (subir_clips.ps1).
// =============================================================================

#include <Arduino.h>

namespace ota {

void begin();               // al arrancar: informa de la copia en uso y del motivo del reinicio
void update(uint32_t now);  // en loop(): atiende la OTA y acepta el firmware tras 60 s sano
bool active();              // hay una actualizacion en curso

}  // namespace ota
