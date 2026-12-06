# Jivo con inteligencia artificial (servidor de JIVO + OpenAI Realtime)

## Cómo se usa

1. **Enséñale su nombre una vez:** da **4 palmadas** (o pulsa `e` en el Monitor Serie). Jivo pita 5 veces; después de cada pitido di **"Jivo"** con voz normal. Pueden hacerlo varias personas de la familia, hasta 12 ejemplos en total. `E` borra los ejemplos.
2. **Llámalo:**

| Dices | Jivo |
|---|---|
| "Jivo" | Te saluda ("¡Ey, qué tal! Dime, ¿qué necesitas?") y te escucha |
| "Jivo, cuéntame un cuento" | Inventa un cuento nuevo y te lo cuenta con voz y ojos tranquilos |
| "Jivo, canta una canción" / "…canta cumpleaños feliz" | Presenta la canción y canta *Estrellita*, *Cumpleaños feliz* o *Martinillo* |
| "Jivo, pon una alarma a las siete para ir al cole" | Guarda la alarma (aunque se apague) y la confirma |
| "Jivo, avísame en cinco minutos" | Temporizador |
| "Jivo, borra las alarmas" | Las borra |
| "Jivo, ¿qué hora es?" / "¿qué día es hoy?" | Lo dice con la hora de internet (UTC−5) |
| "Jivo, una adivinanza" | Te pone una y te dice si acertaste |
| "Jivo, sube / baja el volumen" | Cambia el volumen |
| "Jivo, buenas noches" | Se despide y se duerme |
| "Jivo, para" | Se calla |
| Cualquier pregunta | Responde con frases cortas, como para un niño |

- **Seguir la conversación:** durante 7 s después de cada respuesta puedes seguir hablando sin decir "Jivo". La conversación se recuerda mientras la sesión siga abierta (3 min sin hablar la cierran: `AI_HISTORY_RESET_MS`).
- **Alarma sonando:** se apaga hablándole o con una palmada.
- **Palmadas sin internet:** siguen funcionando (1 cuento, 2 adivinanza, 3 canción, 4 aprender el nombre).

## Cómo funciona

```
 voz ─▶ micrófono ─▶ detector de voz ─▶ ¿empieza por "Jivo"? (en el robot, sin internet)
                                            │ sí
                                            ▼
     robot ──WebSocket (PCM 16 kHz + JSON)──▶ servidor de JIVO ──▶ OpenAI gpt-realtime-2.1-mini
                                                (clave, personalidad,      │
                                                 seguridad, moderación)    │
     altavoz + boca y ojos ◀── voz 16 kHz en streaming ◀───────────────────┘
                          └─▶ funciones en el robot: alarma, temporizador, cantar, volumen, dormir, parar
```

- **Palabra "Jivo":** se reconoce en el robot comparando cada frase con los ejemplos grabados (MFCC + DTW, `src/kws.cpp`). Lo que no empieza por "Jivo" **no sale del robot**. Sin ejemplos guardados, toda frase se envía.
- **El robot no guarda ninguna clave de IA.** Solo conoce la dirección del servidor y su token, que se puede revocar en `servidor/.env`. La clave de OpenAI está solo en el servidor (ver `servidor/README.md`).
- **Voz en streaming:** Jivo empieza a hablar en cuanto llega el primer trozo de audio. El servidor convierte el audio entre 16 kHz (robot) y 24 kHz (OpenAI).
- **Turnos:** el robot marca el fin de tu frase con su detector de voz y el micrófono se tapa mientras Jivo habla.
- **Voz en directo:** en cuanto se sabe que la frase es para la IA (seguimiento, sin ejemplos de "Jivo", o "Jivo" reconocido a mitad de frase) el robot envía el micrófono cada 50 ms mientras hablas; al terminar solo falta el último trozo. Frases de hasta 15 s (`MIC_MAX_UTTER_MS`). Si no era voz (ruido, palmadas) se descarta lo enviado (`cancel`).
- **Sin saldo / límite de OpenAI:** el robot dice "necesito descansar" y no vuelve a intentarlo durante 1 minuto.
- **Personalidad y seguridad infantil:** en `servidor/src/prompt.js`. El servidor además revisa lo que dice Jivo con la API de moderación y corta la respuesta si no es apropiada.
- **Frases fijas:** las de palmadas, alarmas y errores siguen grabadas en el firmware (con la voz anterior, Leda).

## Configuración

| Dónde | Qué |
|---|---|
| `servidor/.env` | Clave de OpenAI, tokens de los robots, modelo y voz |
| `include/secrets.h` | WiFi, dirección del servidor y token del robot. Lo crea `tools\configurar_secretos.ps1` (no va a git) |
| Portal **Jivo-Config** | Tecla `z`, o automático si no hay WiFi. Desde el móvil se elige el WiFi, el servidor y el token |
| `include/config.h` | `AI_FOLLOWUP_MS`, `AI_HISTORY_RESET_MS`, `KWS_SENSITIVITY`, `JIVO_TZ` |

**Servidor en el PC de casa:** arranca `npm start` en `servidor\` y usa `ws://IP-DEL-PC:8080/robot`. Si el robot no conecta, permite el puerto 8080 en el Firewall de Windows. En internet usa `wss://...` (ver `servidor/README.md`).

**Pruebas:**
- **Desde el PC, sin robot:** `node --env-file=.env tools/probar_desde_pc.js <frase.wav>` en `servidor\`.
- **En el robot:** tecla `q` (envía "Jivo, ¿qué hora es?") y `s` (estado de WiFi, IA, alarmas y ejemplos del nombre).
- **Mensajes del robot:** `[IA] servidor rechazo la conexion ... 401` = token incorrecto; `limite` = la cuenta de OpenAI no tiene saldo o se pasó del límite (Jivo dice "necesito descansar").

## Privacidad (importante)

- Solo se envía la frase que empieza por "Jivo" (o la respuesta durante los 7 s siguientes).
- El servidor no guarda conversaciones (salvo `LOG_TRANSCRIPTS=1`, solo para depurar).
- **Niños menores de 13 años:** OpenAI exige activar la retención de datos cero (Zero Data Retention) en la organización. Solicítala antes de usar Jivo con ellos.
