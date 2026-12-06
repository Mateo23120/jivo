# Jivo — qué sabe hacer y cómo ampliarlo

Los juegos de esta página funcionan **sin internet**: ni la voz ni los datos de los niños salen de casa. La conversación con IA (ver [IA.md](IA.md)) sí usa internet.

## Cómo se juega

| Haces | Jivo |
|---|---|
| Le hablas | Pone cara de escucha (las barras siguen tu voz), piensa y responde. La 1ª vez "¡Hola, amiguito!", la 2ª explica los juegos y después va variando las frases |
| **1 palmada** | Cuenta un cuento (3 cuentos, rotan): voz tranquila, ojos relajados y corazones al final |
| **2 palmadas** | Adivinanza (4, rotan): pregunta con la cabeza ladeada, te deja 6.5 s para contestar, da una pista si no dices nada y luego revela la respuesta |
| **3 palmadas** | Canta "la canción de la estrellita": la boca se mueve con cada nota |
| 4 o más palmadas | "¡Cuántas palmadas! ¡Qué ritmo tienes!" y explica los juegos |
| 90 s sin nadie | "Buenas noches" con voz tranquila y se duerme. Hablarle o dar una palmada lo despierta |

**Palmadas:** secas y seguidas (como mucho 1 s entre una y otra). Jivo espera 1.1 s después de la última para contarlas.

### Teclas del Monitor Serie (para probar)

`c` cuento · `g` adivinanza · `j` canción · `v` saludo · `r` repetir tu última frase · `m` medidor del micrófono · `w` diagnóstico del altavoz · `x` parar · `+`/`-` volumen · `0`–`9` expresiones · `h` ayuda

## La cara cuando habla

- **Tono (Mood)** de cada frase: `HAPPY` (ojos sonrientes), `EXCITED` (ojos grandes, saltitos), `CURIOUS` (cabeza ladeada en preguntas), `CALM` (párpados relajados en cuentos), `CARING` (tierno, color lila).
- **Énfasis:** en cada sílaba fuerte los ojos se aprietan un poco y la cabeza sube.
- **Parpadeo natural** en las pausas entre palabras.
- **Boca:** sonrisa cuando está cerrada; al abrir, alterna entre ancha ("a/e") y redonda ("o/u"), y se ve una lengüita cuando abre mucho.
- La boca sigue la voz **real**, con 80 ms de compensación del buffer de audio.

## Cambiar o añadir frases, cuentos y adivinanzas

1. Edita la lista `$FRASES` en `tools/generar_todas.ps1`.
2. Genera todo:
   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\generar_todas.ps1
   ```
3. Si añadiste un clip nuevo, úsalo en `src/conversation.cpp` (por ejemplo, añádelo a `STORIES[]` o `CHATTER[]`).
4. Compila y carga: `pio run -e robot -t upload --upload-port COM4`

Cada segundo de voz ocupa 32 KB. Las frases (7.2 MB) van en su propia partición "clips" de 8 MB, fuera del firmware (`partitions_jivo.csv`), para que quepan dos firmwares de 3 MB y se pueda actualizar por WiFi.

### Actualizar a Jivo

| Qué | Cómo | Cuándo |
|---|---|---|
| Firmware por cable | `pio run -e robot -t upload` | primera vez y si algo va muy mal |
| Firmware por WiFi | `tools\subir_ota.ps1 [-Robot 192.168.x.y]` | lo normal (contraseña `JIVO_OTA_PASSWORD` en `secrets.h`) |
| Frases | `tools\subir_clips.ps1` (cable) | primera vez tras cambiar de tabla y al regenerar frases |

El firmware nuevo arranca **a prueba**: si se reinicia o se cuelga antes de funcionar 60 s con WiFi, el robot vuelve solo al anterior (`[OTA] firmware nuevo aceptado` en el monitor serie confirma que se quedó). Si las frases grabadas no corresponden al firmware, el robot lo avisa (`[VOZ] ERROR`) y se queda callado en vez de reproducir ruido.

## Voz neuronal Piper (más natural)

**Voz actual: Piper `es_MX-claude-high`** (en `tools/piper/`; el runtime de Visual C++ ya está instalado). Después de editar frases, regenera todo con esta voz y vuelve a cargar el firmware:

```powershell
powershell -ExecutionPolicy Bypass -File tools\generar_todas.ps1 -Motor piper -VozPiper es_MX-claude-high
```

Voces disponibles: `es_MX-claude-high`, `es_AR-daniela-high`, `es_MX-ald-medium`. `-LengthScale 1.15` hace que hable más despacio.

## Inteligencia artificial

La conversación libre con IA está descrita en [IA.md](IA.md). La IA corre en el servidor de JIVO (OpenAI Realtime) y el robot no guarda ninguna clave. Gemini se descartó porque sus términos de API prohíben los servicios dirigidos a menores.

Todo lo de esta página (palmadas, cuentos, adivinanzas y canciones grabados) funciona **sin internet**.
