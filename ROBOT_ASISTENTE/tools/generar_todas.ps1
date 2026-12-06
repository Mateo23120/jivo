# =============================================================================
#  generar_todas.ps1 - Genera TODAS las frases de Jivo y su cabecera.
#
#  Uso (desde la carpeta ROBOT_ASISTENTE):
#    Voz de Windows (Helena):
#      powershell -ExecutionPolicy Bypass -File tools\generar_todas.ps1
#    Voz neuronal Piper (requiere el runtime de Visual C++):
#      powershell -ExecutionPolicy Bypass -File tools\generar_todas.ps1 -Motor piper -VozPiper es_MX-claude-high
#
#  Para cambiar o anadir frases, edita la lista $FRASES de abajo y vuelve a
#  ejecutar el script; despues compila y carga el firmware.
# =============================================================================
param(
    [ValidateSet("sapi", "piper", "gemini", "live")] [string] $Motor = "sapi",
    [string] $VozPiper    = "es_MX-claude-high",
    [string] $VozGemini   = "Leda",
    [string] $LengthScale = "1.05"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

# Nombre (identificador C) = texto. Todo el contenido es original y para ninos.
$FRASES = [ordered]@{
    # --- Saludos y charla ---
    HOLA             = "¡Hola! Soy Jivo. ¿Cómo estás hoy?"
    HOLA_AMIGUITO    = "¡Hola, amiguito!"
    MENU             = "Llámame diciendo mi nombre: Jivo. ¡O jugamos con palmadas! Una, para un cuento. Dos, para una adivinanza. ¡Y tres, para cantar!"
    WAKE_REPLY       = "¡Ey, qué tal! Dime, ¿qué necesitas?"
    LISTO            = "¡Listo!"
    NO_ENTENDI       = "Mmm, no te entendí bien. ¿Me lo repites?"
    SIN_INTERNET     = "Uy, ahora no tengo internet. Pero podemos jugar: da una palmada y te cuento un cuento."
    CANSADO          = "Uf, hoy he pensado muchísimo y necesito descansar un poquito. ¿Jugamos con palmadas?"
    ALARMA           = "¡Es la hora! ¡Tu alarma está sonando!"
    TIEMPO           = "¡Tiempo! ¡Se acabó el tiempo!"
    TEST_IA          = "Jivo, ¿qué hora es?"

    # --- Aprender el nombre (4 palmadas) ---
    ENROLL_PIDE      = "¡Hola! Soy Jivo. Para que te escuche cuando digas mi nombre, enséñamelo: da cuatro palmadas."
    ENROLL_INTRO     = "¡Vamos a enseñarme mi nombre! Cuando escuches el pitido, di: Jivo."
    ENROLL_OTRA      = "¡Muy bien! Otra vez."
    ENROLL_OK        = "¡Ya aprendí mi nombre! Llámame cuando quieras diciendo: Jivo."
    ENROLL_FALLO     = "Uy, no te escuché bien. Da cuatro palmadas para intentarlo otra vez."
    RESP_ALEGRA      = "¡Qué bien! Me alegra mucho escucharte."
    RESP_INTERESANTE = "¡Qué interesante! Cuéntame más."
    RESP_ENCANTA     = "¡Me encanta hablar contigo!"
    RESP_DIVERTIDO   = "¡Ja, ja! ¡Qué divertido!"
    RESP_IDEA        = "Mmm... ¡Qué buena idea!"
    DESPIERTO        = "¡Uy! Me quedé dormido. ¡Hola otra vez!"
    BUENAS_NOCHES    = "Tengo un poquito de sueño... Si me necesitas, háblame. Buenas noches."
    MUCHAS_PALMADAS  = "¡Cuántas palmadas! ¡Qué ritmo tienes!"

    # --- Cuentos (1 palmada) ---
    CUENTO_INTRO     = "¡Un cuento! Ponte cómodo y escucha."
    CUENTO_ESTRELLA  = "Había una vez una estrellita muy pequeña que vivía en el cielo. Todas las noches brillaba y brillaba, pero se sentía un poco solita. Una noche, una luciérnaga subió volando, muy alto, muy alto, y le dijo: ¡Hola, estrellita! ¿Quieres ser mi amiga? La estrellita brilló de alegría. Desde entonces, cada noche, la luciérnaga y la estrellita juegan a brillar juntas: una en el cielo, y otra en el jardín. Y colorín colorado, este cuento se ha acabado."
    CUENTO_ROBOT     = "Había una vez un pequeño robot que sabía contar, saltar y bailar... pero no sabía reír. Un día conoció a una niña muy simpática, que le contó un chiste: ¿Qué le dijo un semáforo a otro? ¡No me mires, que me estoy cambiando! El robot pensó, y pensó... y de pronto sus luces empezaron a parpadear: ¡ja, ja, ja! ¡Había aprendido a reír! Desde ese día, el robot y la niña se cuentan chistes todas las tardes. Y colorín colorado, este cuento se ha acabado."
    CUENTO_NUBE      = "Había una vez una nube blanca y esponjosa que quería ayudar a las flores del jardín. Las flores tenían mucha sed, y estaban tristes. Entonces la nube respiró hondo, se puso gordita, gordita... y empezó a llover: plic, plic, plic. Las flores bebieron agua fresca y se pusieron muy contentas. Al final salió el sol, y juntos pintaron un arcoíris enorme en el cielo. Y colorín colorado, este cuento se ha acabado."
    CUENTO_FIN       = "¿Te gustó el cuento?"

    # --- Adivinanzas (2 palmadas): pregunta y respuesta ---
    ADIV_INTRO       = "¡Una adivinanza! Escucha bien."
    ADIV1_P          = "Tengo orejas largas, una colita redonda, y salto y salto por el campo. ¿Quién soy?"
    ADIV1_R          = "¡Soy un conejo! ¿Lo adivinaste?"
    ADIV2_P          = "Salgo por la noche, brillo en el cielo, y a veces soy redonda como una galleta. ¿Quién soy?"
    ADIV2_R          = "¡Soy la luna! ¡Muy bien!"
    ADIV3_P          = "Tengo teclas blancas y negras, y cuando me tocas, hago música. ¿Qué soy?"
    ADIV3_R          = "¡Soy un piano! ¡Qué listo eres!"
    ADIV4_P          = "Tengo cuatro patas, digo guau guau, y muevo la cola cuando estoy contento. ¿Quién soy?"
    ADIV4_R          = "¡Soy un perrito! ¡Guau!"
    ADIV_PISTA       = "Mmm... piénsalo un poquito."

    # --- Cancion (3 palmadas) ---
    CANTO_INTRO      = "¡A cantar! Esta es la canción de la estrellita."
    CANTO_FIN        = "¡Bravo! ¡Qué bien cantamos!"
}

$gen = Join-Path $PSScriptRoot "generar_voz.ps1"
$ok = 0
foreach ($k in $FRASES.Keys) {
    $args = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $gen, "-Nombre", $k, "-Texto", $FRASES[$k], "-Motor", $Motor)
    if ($Motor -eq "piper")  { $args += @("-VozPiper", $VozPiper, "-LengthScale", $LengthScale) }
    if ($Motor -eq "gemini" -or $Motor -eq "live") { $args += @("-VozGemini", $VozGemini) }
    $res = & powershell @args 2>&1
    if ($LASTEXITCODE -ne 0) { Write-Host "ERROR en $k :"; $res | Write-Host; exit 1 }
    ($res | Select-Object -First 1) | Write-Host
    $ok++
}

# Cabecera con todas las declaraciones
$h = New-Object System.Text.StringBuilder
[void]$h.AppendLine("// GENERADO por tools/generar_todas.ps1 - no editar a mano.")
[void]$h.AppendLine("// Motor de voz: $Motor" + $(if ($Motor -eq "piper") { " ($VozPiper)" } elseif ($Motor -eq "gemini" -or $Motor -eq "live") { " ($VozGemini)" } else { "" }))
[void]$h.AppendLine("#pragma once")
foreach ($k in $FRASES.Keys) {
    $t = $FRASES[$k]; if ($t.Length -gt 60) { $t = $t.Substring(0, 57) + "..." }
    [void]$h.AppendLine(("extern const audio::Clip CLIP_{0,-17} // {1}" -f ($k + ";"), $t))
}
$hp = Join-Path $root "include\voice_clips_list.h"
[System.IO.File]::WriteAllText($hp, $h.ToString(), (New-Object System.Text.UTF8Encoding($false)))
Write-Host "`n$ok frases generadas. Cabecera: $hp"
