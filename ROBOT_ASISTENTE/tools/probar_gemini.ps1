# =============================================================================
#  probar_gemini.ps1 - Comprueba la API de Gemini con tu clave (desde el PC):
#   1) modelos disponibles   2) chat con audio + JSON   3) voz (TTS) y muestras
# =============================================================================
param(
    [string]$ChatModel = "gemini-3.5-flash-lite",
    [string]$TtsModel  = "gemini-3.8-flash-tts",
    [string[]]$Voces   = @("Leda", "Puck", "Achird", "Laomedeia")
)
$ErrorActionPreference = "Stop"
. "$PSScriptRoot\gemini_api.ps1"
$out = Join-Path $PSScriptRoot "out\gemini"
New-Item -ItemType Directory -Force $out | Out-Null

Write-Host "== 1) Modelos ==" -ForegroundColor Cyan
$r = Invoke-Gemini -Method GET -Path "models?pageSize=200"
Write-Host "HTTP $($r.Status) ($($r.Ms) ms)"
if ($r.Status -ne 200) { Write-Host $r.Body.Substring(0, [Math]::Min(600, $r.Body.Length)); exit 1 }
$models = ([regex]::Matches($r.Body, '"name"\s*:\s*"models/([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
$models | Where-Object { $_ -match 'flash' } | ForEach-Object { "  $_" }

Write-Host "`n== 2) Chat con audio ($ChatModel) ==" -ForegroundColor Cyan
$wav = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot "out\HOLA.wav"))
$b64 = [Convert]::ToBase64String($wav)
$body = @"
{"systemInstruction":{"parts":[{"text":"Eres Jivo, un robot amigo de ninos. Responde en espanol, breve."}]},
 "contents":[{"role":"user","parts":[{"text":"Transcribe el audio y responde."},{"inlineData":{"mimeType":"audio/wav","data":"$b64"}}]}],
 "generationConfig":{"responseMimeType":"application/json","responseSchema":{"type":"OBJECT","properties":{"transcripcion":{"type":"STRING"},"respuesta":{"type":"STRING"}},"required":["transcripcion","respuesta"]}}}
"@
$r = Invoke-Gemini -Path "models/${ChatModel}:generateContent" -Body $body
Write-Host "HTTP $($r.Status) ($($r.Ms) ms)"
$t = [regex]::Match($r.Body, '"text"\s*:\s*"((?:[^"\\]|\\.)*)"').Groups[1].Value
if ($t) { Write-Host "  $t" } else { Write-Host $r.Body.Substring(0, [Math]::Min(800, $r.Body.Length)) }
$u = [regex]::Match($r.Body, '"usageMetadata"[\s\S]*?\}').Value; if ($u) { Write-Host "  $($u -replace '\s+',' ')" }

Write-Host "`n== 3) Voz ($TtsModel) ==" -ForegroundColor Cyan
$texto = "¡Ey, qué tal! Soy Jivo. ¿Quieres que te cuente un cuento?"
$variants = [ordered]@{
    A_voice_style_L16 = '{"contents":[{"role":"user","parts":[{"text":"TXT","speech_metadata":{"style":"alegre, calida y cercana, como hablandole a un nino pequeno"}}]}],"generationConfig":{"responseModalities":["AUDIO"],"speechConfig":{"voiceConfig":{"voice":"VOZ"}},"responseFormat":{"audio":{"mimeType":"AUDIO_L16","sampleRate":16000}}}}'
    B_voice_L16       = '{"contents":[{"role":"user","parts":[{"text":"TXT"}]}],"generationConfig":{"responseModalities":["AUDIO"],"speechConfig":{"voiceConfig":{"voice":"VOZ"}},"responseFormat":{"audio":{"mimeType":"AUDIO_L16","sampleRate":16000}}}}'
    C_prebuilt        = '{"contents":[{"role":"user","parts":[{"text":"TXT"}]}],"generationConfig":{"responseModalities":["AUDIO"],"speechConfig":{"voiceConfig":{"prebuiltVoiceConfig":{"voiceName":"VOZ"}}}}}'
}
$ok = $null
foreach ($k in $variants.Keys) {
    $b = $variants[$k].Replace("TXT", $texto).Replace("VOZ", $Voces[0])
    $r = Invoke-Gemini -Path "models/${TtsModel}:generateContent" -Body $b
    $a = Get-GeminiAudioBytes $r.Body
    if ($r.Status -eq 200 -and $a) {
        $riff = [Text.Encoding]::ASCII.GetString($a.Bytes, 0, 4)
        Write-Host ("  {0}: OK {1} ms, {2} bytes, mime='{3}', cabecera='{4}'" -f $k, $r.Ms, $a.Bytes.Length, $a.Mime, $riff)
        if (-not $ok) { $ok = $k }
    } else {
        $msg = [regex]::Match($r.Body, '"message"\s*:\s*"((?:[^"\\]|\\.)*)"').Groups[1].Value
        Write-Host ("  {0}: HTTP {1} {2}" -f $k, $r.Status, $msg)
    }
}
if (-not $ok) { Write-Host "Ninguna variante TTS funciono."; exit 1 }
Write-Host "  -> variante elegida: $ok"

foreach ($v in $Voces) {
    $b = $variants[$ok].Replace("TXT", "¡Ey, qué tal! Soy Jivo, tu amigo robot. ¿Quieres que te cuente un cuento, o prefieres una adivinanza?").Replace("VOZ", $v)
    $r = Invoke-Gemini -Path "models/${TtsModel}:generateContent" -Body $b
    $a = Get-GeminiAudioBytes $r.Body
    if (-not $a) { Write-Host "  $v : HTTP $($r.Status)"; continue }
    $bytes = $a.Bytes
    if ([Text.Encoding]::ASCII.GetString($bytes, 0, 4) -ne "RIFF") {
        $rate = 24000; $mm = [regex]::Match($a.Mime, 'rate=(\d+)'); if ($mm.Success) { $rate = [int]$mm.Groups[1].Value } elseif ($ok -ne "C_prebuilt") { $rate = 16000 }
        $bytes = New-WavBytes $bytes $rate
    }
    $f = Join-Path $out "voz_$v.wav"; [IO.File]::WriteAllBytes($f, $bytes)
    Write-Host ("  {0}: {1} ms -> {2}" -f $v, $r.Ms, $f)
}
