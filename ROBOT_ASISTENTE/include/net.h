#pragma once
// =============================================================================
//  net.h - WiFi, hora por internet (NTP) y portal de configuracion.
//
//  Credenciales: primero las guardadas en la memoria del robot (NVS, puestas
//  desde el portal); si no hay, las de include/secrets.h.
//  Sin red configurada, Jivo crea la red WiFi "Jivo-Config": conectate desde
//  el movil, se abre una pagina para elegir el WiFi y el servidor de Jivo.
//  El robot NO guarda ninguna clave de IA: solo la URL del servidor y su token.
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

// Servidor de JIVO (ws://... o wss://...) y token de este robot (vacios si no hay).
// Validos mientras dure el programa.
const char* serverUrl();
const char* deviceToken();

// Abre el portal de configuracion (tecla z).
void startPortal();

// Hora local formateada, p. ej. "sabado 29 de noviembre de 2026, 15:42".
String localTimeText();

}  // namespace net
