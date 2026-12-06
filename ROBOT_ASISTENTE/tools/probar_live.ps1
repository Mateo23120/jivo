# =============================================================================
#  probar_live.ps1 - Prueba la Live API de Gemini (voz -> voz por WebSocket)
#  con un audio de ejemplo. Guarda la respuesta en tools/out/gemini/live_*.wav
# =============================================================================
param(
    [string]$Model = "gemini-3.1-flash-live-preview",
    [string]$Wav   = "out\TEST_IA.wav",
    [string]$Voice = "Leda",
    [switch]$Texto,
    [switch]$Manual    # VAD propio (activityStart/End) + herramientas, como el robot
)
$ErrorActionPreference = "Stop"
. "$PSScriptRoot\gemini_api.ps1"
$key = Get-JivoSecret "GEMINI_API_KEY"
$out = Join-Path $PSScriptRoot "out\gemini"; New-Item -ItemType Directory -Force $out | Out-Null

$ws = New-Object System.Net.WebSockets.ClientWebSocket
$ws.Options.SetRequestHeader("x-goog-api-key", $key)
$uri = [Uri]"wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent"
$ct = [Threading.CancellationToken]::None
$sw = [Diagnostics.Stopwatch]::StartNew()
try { $ws.ConnectAsync($uri, $ct).Wait() } catch { Write-Host "No conecta: $($_.Exception.InnerException.Message)"; exit 1 }
Write-Host "Conectado en $($sw.ElapsedMilliseconds) ms"

function Send-Json($s) {
    $b = [Text.Encoding]::UTF8.GetBytes($s)
    $ws.SendAsync([ArraySegment[byte]]::new($b), [Net.WebSockets.WebSocketMessageType]::Text, $true, $ct).Wait()
}
function Recv-Json([int]$timeoutMs = 20000) {
    $buf = New-Object byte[] 65536; $ms = New-Object IO.MemoryStream
    $cts = New-Object Threading.CancellationTokenSource($timeoutMs)
    do {
        $t = $ws.ReceiveAsync([ArraySegment[byte]]::new($buf), $cts.Token)
        try { $t.Wait() } catch { return $null }
        $r = $t.Result
        if ($r.MessageType -eq [Net.WebSockets.WebSocketMessageType]::Close) {
            Write-Host "Cerrado por el servidor: $($ws.CloseStatus) $($ws.CloseStatusDescription)"; return $null }
        $ms.Write($buf, 0, $r.Count)
    } while (-not $r.EndOfMessage)
    return [Text.Encoding]::UTF8.GetString($ms.ToArray())
}

$sys = "Eres Jivo, un robot amigo de ninos. Responde en espanol latino, con frases cortas y alegres."
$setup = '{"setup":{"model":"models/' + $Model + '","generationConfig":{"responseModalities":["AUDIO"],' +
         '"speechConfig":{"voiceConfig":{"prebuiltVoiceConfig":{"voiceName":"' + $Voice + '"}}}},' +
         '"systemInstruction":{"parts":[{"text":"' + $sys + ' Hora local: sabado 29 de noviembre de 2026, 16:05."}]},"outputAudioTranscription":{},"inputAudioTranscription":{}'
if ($Manual) {
    $setup += ',"realtimeInputConfig":{"automaticActivityDetection":{"disabled":true}},"tools":[{"functionDeclarations":[' +
      '{"name":"poner_alarma","description":"Pone una alarma a una hora del dia","parameters":{"type":"OBJECT","properties":{"hora":{"type":"INTEGER"},"minuto":{"type":"INTEGER"},"etiqueta":{"type":"STRING"}},"required":["hora","minuto"]}},' +
      '{"name":"cantar_cancion","description":"Jivo canta una cancion","parameters":{"type":"OBJECT","properties":{"cancion":{"type":"STRING","enum":["estrellita","cumpleanos","martinillo"]}},"required":["cancion"]}}]}]'
}
$setup += '}}'
Send-Json $setup
$m = Recv-Json
Write-Host "setup -> $($m.Substring(0, [Math]::Min(200, $m.Length)))"
if ($m -notmatch 'setupComplete') { exit 1 }

$sw.Restart()
if ($Texto) {
    Send-Json '{"clientContent":{"turns":[{"role":"user","parts":[{"text":"Jivo, ¿que hora es? Son las 4 de la tarde."}]}],"turnComplete":true}}'
} else {
    # PCM 16 kHz del WAV (sin cabecera), en trozos de 100 ms
    $b = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot $Wav)); $pcm = $b[44..($b.Length - 1)]
    if ($Manual) { Send-Json '{"realtimeInput":{"activityStart":{}}}' }
    for ($i = 0; $i -lt $pcm.Length; $i += 3200) {
        $n = [Math]::Min(3200, $pcm.Length - $i)
        $chunk = [Convert]::ToBase64String($pcm, $i, $n)
        Send-Json ('{"realtimeInput":{"audio":{"data":"' + $chunk + '","mimeType":"audio/pcm;rate=16000"}}}')
    }
    if ($Manual) {
        Send-Json '{"realtimeInput":{"activityEnd":{}}}'
    } else {
        # 1 s de silencio para que detecte el final de la frase, y fin de stream
        $sil = [Convert]::ToBase64String((New-Object byte[] 32000))
        Send-Json ('{"realtimeInput":{"audio":{"data":"' + $sil + '","mimeType":"audio/pcm;rate=16000"}}}')
        Send-Json '{"realtimeInput":{"audioStreamEnd":true}}'
    }
}
Write-Host "Enviado en $($sw.ElapsedMilliseconds) ms"

$audio = New-Object IO.MemoryStream; $first = -1; $txtIn = ""; $txtOut = ""; $rate = 24000
while ($true) {
    $m = Recv-Json 30000
    if (-not $m) { Write-Host "(sin mas mensajes)"; break }
    foreach ($d in [regex]::Matches($m, '"data"\s*:\s*"([A-Za-z0-9+/=]+)"')) {
        if ($first -lt 0) { $first = $sw.ElapsedMilliseconds }
        $bb = [Convert]::FromBase64String($d.Groups[1].Value); $audio.Write($bb, 0, $bb.Length)
    }
    $rr = [regex]::Match($m, 'rate=(\d+)'); if ($rr.Success) { $rate = [int]$rr.Groups[1].Value }
    $ti = [regex]::Match($m, '"inputTranscription"\s*:\s*\{\s*"text"\s*:\s*"((?:[^"\\]|\\.)*)"'); if ($ti.Success) { $txtIn += $ti.Groups[1].Value }
    $to = [regex]::Match($m, '"outputTranscription"\s*:\s*\{\s*"text"\s*:\s*"((?:[^"\\]|\\.)*)"'); if ($to.Success) { $txtOut += $to.Groups[1].Value }
    if ($m -match '"toolCall"') {
        Write-Host "toolCall: $(($m -replace '\s+',' ').Substring(0, [Math]::Min(300, ($m -replace '\s+',' ').Length)))"
        $id = [regex]::Match($m, '"id"\s*:\s*"([^"]+)"').Groups[1].Value
        $nm = [regex]::Match($m, '"name"\s*:\s*"([^"]+)"').Groups[1].Value
        Send-Json ('{"toolResponse":{"functionResponses":[{"id":"' + $id + '","name":"' + $nm + '","response":{"resultado":"hecho"}}]}}')
        continue
    }
    if ($m -match '"turnComplete"\s*:\s*true') { break }
    if ($m -notmatch '"data"|Transcription|usageMetadata') { Write-Host "msg: $($m.Substring(0, [Math]::Min(300, $m.Length)))" }
}
$total = $sw.ElapsedMilliseconds
Write-Host "Oyo:      $txtIn"
Write-Host "Respondio: $txtOut"
Write-Host ("Primer audio a los {0} ms, total {1} ms, {2:N1} s de audio a {3} Hz" -f $first, $total, ($audio.Length / 2 / $rate), $rate)
if ($audio.Length) { $f = Join-Path $out "live_$Voice.wav"; [IO.File]::WriteAllBytes($f, (New-WavBytes $audio.ToArray() $rate)); Write-Host "Guardado: $f" }
$ws.Dispose()
