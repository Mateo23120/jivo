# Jivo con inteligencia artificial (Google AI Studio / Gemini Live)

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

- **Seguir la conversación:** durante 7 s después de cada respuesta puedes seguir hablando sin decir "Jivo". La conversación se recuerda mientras la sesión siga abierta (25 s sin hablar la cierran).
- **Alarma sonando:** se apaga hablándole o con una palmada.
- **Palmadas sin internet:** siguen funcionando (1 cuento, 2 adivinanza, 3 canción, 4 aprender el nombre).

## Cómo funciona

```
 voz ─▶ micrófono ─▶ detector de voz ─▶ ¿empieza por "Jivo"? (en el robot, sin internet)
                                            │ sí (incluso a mitad de frase: abre ya la sesión)
                                            ▼
          WebSocket TLS ─▶ Gemini 3.1 Flash Live (voz "Leda")
          frase en trozos de 100 ms ─▶ respuesta en AUDIO que llega en streaming
                                            │                    └─▶ funciones: alarma, temporizador,
                                            ▼                        cantar, volumen, dormir, parar
             24 kHz ─▶ 16 kHz ─▶ altavoz (filtro de graves) + boca y ojos sincronizados
```

- **Palabra "Jivo":** se reconoce comparando cada frase con los ejemplos grabados (huellas MFCC + DTW, en `src/kws.cpp`). Lo que no empieza por "Jivo" **no sale del robot**.
  - A los 1.2 s de frase Jivo ya comprueba si empezó por "Jivo"; si es así, abre la conexión mientras sigues hablando.
  - **Sin ejemplos guardados**, toda frase se envía a Gemini. Conviene enseñarle el nombre.
- **Voz en streaming:** Jivo empieza a hablar en cuanto llega el primer trozo de audio, sin esperar la respuesta completa. Si la red se retrasa, rellena con silencio sin chasquidos.
- **Detección de turnos propia:** el detector de voz de Google está desactivado. El robot marca el inicio y el fin de tu frase (`activityStart` / `activityEnd`), y el micrófono se tapa mientras Jivo habla.
- **Personalidad y seguridad infantil** (`SYSTEM_PROMPT` en `src/ai.cpp`):
  - Frases cortas, sin temas de adultos; ante peligro, dolor o emergencias, pide buscar a un adulto.
  - No pide datos personales y no finge ser humano.
- **Frases fijas:** las de palmadas, alarmas, errores y aprender el nombre se generaron con la misma voz Leda (`tools\generar_todas.ps1 -Motor live`), así Jivo siempre suena igual.

## Por qué la Live API y no texto + voz por separado

Medido con tu clave (plan gratuito):

| Opción | Límite gratuito | Resultado |
|---|---|---|
| Modelos de voz TTS (`gemini-3.8-flash-tts`, `-lite-tts`) | **10 frases al día** por modelo, 3 por minuto | No sirve para un asistente |
| **Live API** (`gemini-3.1-flash-live-preview`) | Sin agotarse en las pruebas (más de 50 sesiones seguidas) | ✔ Voz en ~0.7–2 s |

Si un día se agota el cupo, Jivo dice su frase local "necesito descansar un poquito" y siguen funcionando las palmadas.

## Configuración

| Dónde | Qué |
|---|---|
| `include/secrets.h` | Clave y WiFi (lo crea `tools\configurar_secretos.ps1`; no lo compartas) |
| Portal **Jivo-Config** | Tecla `z`, o automático si no hay WiFi. Conéctate desde el móvil a la red "Jivo-Config" para elegir el WiFi o pegar otra clave |
| `include/config.h` | `GEMINI_LIVE_MODEL`, `GEMINI_VOICE` (Leda), `AI_FOLLOWUP_MS`, `KWS_SENSITIVITY`, `JIVO_TZ` |

**Cambiar la voz:** pon otra en `GEMINI_VOICE` (Puck, Achird, Laomedeia, Zephyr…) y regenera las frases fijas con esa voz:

```powershell
powershell -ExecutionPolicy Bypass -File tools\generar_todas.ps1 -Motor live -VozGemini Leda
```

**Pruebas:**
- **Desde el PC:** `tools\probar_live.ps1 -Manual` (voz a voz con funciones).
- **En el robot:** tecla `q` (envía "Jivo, ¿qué hora es?") y `s` (estado de WiFi, IA, alarmas y ejemplos del nombre).

## Privacidad (importante)

- Los términos de la API de Gemini piden ser mayor de 18 años y no la permiten en servicios para menores. El uso con niños es decisión y responsabilidad del adulto.
- En el **plan gratuito**, Google puede usar lo enviado para mejorar sus productos y revisores humanos pueden verlo. Por eso Jivo solo envía la frase que empieza por "Jivo". En el plan de pago Google no usa los datos.
- La clave se escribió en un chat: conviene **crear una nueva** en AI Studio y guardarla con `tools\configurar_secretos.ps1`.
