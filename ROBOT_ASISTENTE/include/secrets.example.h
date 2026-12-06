#pragma once
// Ejemplo de include/secrets.h (el real lo crea tools/configurar_secretos.ps1).
// El robot NO lleva ninguna clave de IA: la clave de OpenAI vive solo en el
// servidor (servidor/.env). Aqui van el WiFi, la direccion del servidor y el
// token de este robot (uno de DEVICE_TOKENS en servidor/.env).
// Si falta algo, Jivo abre el portal WiFi "Jivo-Config" para configurarlo desde el movil.
#define WIFI_SSID         ""
#define WIFI_PASS         ""
#define JIVO_SERVER_URL   ""   // p. ej. "ws://192.168.1.50:8080/robot" o "wss://jivo.tudominio.com/robot"
#define JIVO_DEVICE_TOKEN ""
#define JIVO_OTA_PASSWORD ""   // para actualizar por WiFi (tools/subir_ota.ps1); vacio = OTA apagada
