#pragma once
// =============================================================================
//  net.h - WiFi, hora por internet (NTP) y portal de configuracion.
//
//  Credenciales: primero las guardadas en la memoria del robot (NVS, puestas
//  desde el portal); si no hay, las de include/secrets.h.
//  Sin red configurada, Jivo crea la red WiFi "Jivo-Config": conectate desde
//  el movil, se abre una pagina para elegir el WiFi y pegar la clave de IA.
//
//  Todo corre en una tarea propia (core 0); las funciones no bloquean.
// =============================================================================

#include <Arduino.h>

namespace net {

bool begin();

bool connected();          // WiFi conectado
bool timeValid();          // hora sincronizada por NTP
bool portalActive();       // modo configuracion (red "Jivo-Config")
int  rssi();

// Clave de la API de IA (vacia si no hay). Valida mientras dure el programa.
const char* apiKey();

// Abre el portal de configuracion (tecla z).
void startPortal();

// Hora local formateada, p. ej. "sabado 29 de noviembre de 2026, 15:42".
String localTimeText();

}  // namespace net
