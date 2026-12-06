# Jivo — qué sabe hacer y cómo ampliarlo

Jivo funciona **sin internet**: ni la voz ni los datos de los niños salen de casa.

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

Cada segundo de voz ocupa 32 KB. La app tiene 10 MB (`partitions_jivo.csv`); ahora se usa el 65 %.

## Voz neuronal Piper (más natural)

**Voz actual: Piper `es_MX-claude-high`** (en `tools/piper/`; el runtime de Visual C++ ya está instalado). Después de editar frases, regenera todo con esta voz y vuelve a cargar el firmware:

```powershell
powershell -ExecutionPolicy Bypass -File tools\generar_todas.ps1 -Motor piper -VozPiper es_MX-claude-high
```

Voces disponibles: `es_MX-claude-high`, `es_AR-daniela-high`, `es_MX-ald-medium`. `-LengthScale 1.15` hace que hable más despacio.

## Por qué no usa Gemini (ni otra IA en la nube, por ahora)

Los términos de la API de Gemini (vigentes desde el 23-03-2026) exigen tener 18 años o más y prohíben usarla en servicios *"dirigidos o que probablemente usen menores de 18 años"*. Además, en el plan gratuito Google usa lo enviado para mejorar sus productos, revisores humanos pueden verlo, y piden no enviar información personal. Por eso se decidió mantener a Jivo sin nube.

Si en el futuro se quiere conversación libre, hay que elegir un proveedor cuyos términos permitan productos para menores con salvaguardas, en plan de pago y sin retención de datos. El punto de integración ya existe: en el estado `THINK` de `conversation.cpp`, `mic::lastUtterance()` da la frase grabada a 16 kHz / 16 bit / mono.
