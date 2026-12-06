# =============================================================================
#  gemini_api.ps1 - Funciones comunes para usar la API de Gemini desde el PC.
#  Se carga con:  . "$PSScriptRoot\gemini_api.ps1"
#  La clave se lee de include/secrets.h y NUNCA se imprime.
# =============================================================================
Add-Type -AssemblyName System.Net.Http

$script:GeminiBase = "https://generativelanguage.googleapis.com/v1beta"

function Get-JivoSecret([string]$name) {
    $root = Split-Path -Parent $PSScriptRoot
    $f = Join-Path $root "include\secrets.h"
    if (-not (Test-Path $f)) { throw "Falta include\secrets.h (ejecuta tools\configurar_secretos.ps1)" }
    $m = Select-String -Path $f -Pattern ('#define\s+' + $name + '\s+"(.*)"')
    if (-not $m) { throw "No esta $name en secrets.h" }
    return ($m.Matches[0].Groups[1].Value -replace '\\"', '"' -replace '\\\\', '\')
}

function Invoke-Gemini {
    param([string]$Method = "POST", [string]$Path, [string]$Body = $null, [int]$TimeoutSec = 120)
    $key = Get-JivoSecret "GEMINI_API_KEY"
    $h = New-Object System.Net.Http.HttpClient
    $h.Timeout = [TimeSpan]::FromSeconds($TimeoutSec)
    $req = New-Object System.Net.Http.HttpRequestMessage([System.Net.Http.HttpMethod]::new($Method), "$script:GeminiBase/$Path")
    [void]$req.Headers.TryAddWithoutValidation("x-goog-api-key", $key)
    if ($Body) { $req.Content = New-Object System.Net.Http.StringContent($Body, [Text.Encoding]::UTF8, "application/json") }
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $resp = $h.SendAsync($req).Result
    $txt  = $resp.Content.ReadAsStringAsync().Result
    $sw.Stop()
    $h.Dispose()
    return [pscustomobject]@{ Status = [int]$resp.StatusCode; Body = $txt; Ms = $sw.ElapsedMilliseconds }
}

# Extrae el primer bloque base64 de audio ("data": "...") de una respuesta TTS.
function Get-GeminiAudioBytes([string]$json) {
    $m = [regex]::Match($json, '"data"\s*:\s*"([A-Za-z0-9+/=]+)"')
    if (-not $m.Success) { return $null }
    $mime = [regex]::Match($json, '"mimeType"\s*:\s*"([^"]+)"').Groups[1].Value
    return [pscustomobject]@{ Bytes = [Convert]::FromBase64String($m.Groups[1].Value); Mime = $mime }
}

# Envuelve PCM 16 bit mono en un WAV.
function New-WavBytes([byte[]]$pcm, [int]$rate) {
    $ms = New-Object System.IO.MemoryStream
    $w = New-Object System.IO.BinaryWriter($ms)
    $w.Write([Text.Encoding]::ASCII.GetBytes("RIFF")); $w.Write([int](36 + $pcm.Length))
    $w.Write([Text.Encoding]::ASCII.GetBytes("WAVEfmt ")); $w.Write([int]16)
    $w.Write([int16]1); $w.Write([int16]1); $w.Write([int]$rate); $w.Write([int]($rate * 2))
    $w.Write([int16]2); $w.Write([int16]16)
    $w.Write([Text.Encoding]::ASCII.GetBytes("data")); $w.Write([int]$pcm.Length); $w.Write($pcm)
    $w.Flush(); $b = $ms.ToArray(); $w.Dispose(); return $b
}

# Lee un texto en voz alta con la Live API (voz Leda) y devuelve PCM 24 kHz +
# la transcripcion de lo que dijo (para comprobar que lo leyo exacto).
function Invoke-GeminiLiveSay([string]$Text, [string]$Voice = "Leda", [string]$Model = "gemini-3.1-flash-live-preview") {
    $key = Get-JivoSecret "GEMINI_API_KEY"
    $ws = New-Object System.Net.WebSockets.ClientWebSocket
    $ws.Options.SetRequestHeader("x-goog-api-key", $key)
    $ct = [Threading.CancellationToken]::None
    $ws.ConnectAsync([Uri]"wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent", $ct).Wait()
    $send = { param($s) $b = [Text.Encoding]::UTF8.GetBytes($s); $ws.SendAsync([ArraySegment[byte]]::new($b), [Net.WebSockets.WebSocketMessageType]::Text, $true, $ct).Wait() }
    $recv = {
        $buf = New-Object byte[] 65536; $ms = New-Object IO.MemoryStream
        $cts = New-Object Threading.CancellationTokenSource(30000)
        do { $t = $ws.ReceiveAsync([ArraySegment[byte]]::new($buf), $cts.Token); try { $t.Wait() } catch { return $null }
             $r = $t.Result; if ($r.MessageType -eq 'Close') { return $null }; $ms.Write($buf, 0, $r.Count) } while (-not $r.EndOfMessage)
        [Text.Encoding]::UTF8.GetString($ms.ToArray())
    }
    $sys = "Eres la voz de Jivo, un robot amigo de ninos. Tu UNICA tarea: leer en voz alta EXACTAMENTE el texto que te dan, palabra por palabra, sin anadir, quitar ni cambiar nada, sin saludar ni comentar. Lee con voz alegre, calida y clara, en espanol latino."
    & $send ('{"setup":{"model":"models/' + $Model + '","generationConfig":{"responseModalities":["AUDIO"],"speechConfig":{"voiceConfig":{"prebuiltVoiceConfig":{"voiceName":"' + $Voice + '"}}}},"systemInstruction":{"parts":[{"text":"' + $sys + '"}]},"outputAudioTranscription":{}}}')
    $m = & $recv; if ($m -notmatch 'setupComplete') { $ws.Dispose(); throw "Live: sin setupComplete" }
    & $send ('{"clientContent":{"turns":[{"role":"user","parts":[{"text":' + (ConvertTo-Json ("Lee exactamente: " + $Text)) + '}]}],"turnComplete":true}}')
    $audio = New-Object IO.MemoryStream; $said = ""
    while ($true) {
        $m = & $recv; if (-not $m) { break }
        foreach ($d in [regex]::Matches($m, '"data"\s*:\s*"([A-Za-z0-9+/=]+)"')) { $bb = [Convert]::FromBase64String($d.Groups[1].Value); $audio.Write($bb, 0, $bb.Length) }
        $to = [regex]::Match($m, '"outputTranscription"\s*:\s*\{\s*"text"\s*:\s*"((?:[^"\\]|\\.)*)"'); if ($to.Success) { $said += $to.Groups[1].Value }
        if ($m -match '"turnComplete"\s*:\s*true') { break }
    }
    $ws.Dispose()
    return [pscustomobject]@{ Pcm = $audio.ToArray(); Said = $said }
}

# Parecido entre dos textos (0..1), ignorando mayusculas, tildes y signos.
function Get-TextSimilarity([string]$a, [string]$b) {
    $norm = { param($s) $s = $s.ToLowerInvariant().Normalize([Text.NormalizationForm]::FormD); (($s -replace '\p{Mn}', '') -replace '[^a-z0-9n ]', ' ' -replace '\s+', ' ').Trim().Split(' ') }
    $wa = & $norm $a; $wb = & $norm $b
    $common = ($wa | Where-Object { $wb -contains $_ }).Count
    return [double]$common / [Math]::Max($wa.Count, $wb.Count)
}