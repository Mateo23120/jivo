# =============================================================================
#  generar_voz.ps1 - Convierte una frase en un clip de audio para el robot.
#
#  Usa una voz TTS de Windows (por defecto "Microsoft Helena", espanol), sin
#  internet. Genera:
#    tools/out/<Nombre>.wav             -> para escucharlo en el PC
#    clips/clip_<nombre>.cpp            -> el audio (tools/empaquetar_clips.py lo lleva a la Flash)
#
#  Formato: 16000 Hz, 16 bit con signo, mono (el estandar de audio del robot).
#  Ademas recorta los silencios, filtra los graves que saturan un altavoz
#  pequeno, comprime la voz para que se oiga fuerte y normaliza a -1 dBFS.
#
#  Uso (desde la carpeta ROBOT_ASISTENTE):
#    powershell -ExecutionPolicy Bypass -File tools\generar_voz.ps1 -Nombre HOLA -Texto "Hola, soy Jivo. Como estas hoy?"
#  Opciones: -Velocidad -10..10   -Tono "+10%"   -Voz "Microsoft Helena Desktop"
# =============================================================================
param(
    [Parameter(Mandatory = $true)] [string] $Nombre,
    [Parameter(Mandatory = $true)] [string] $Texto,
    [int]    $Velocidad = -1,
    [string] $Tono      = "+10%",
    [string] $Voz       = "Microsoft Helena Desktop",
    [ValidateSet("sapi", "piper", "gemini", "live")] [string] $Motor = "sapi",
    [string] $VozGemini   = "Leda",                # voz de Gemini (la de Jivo)
    [string] $VozPiper    = "es_MX-claude-high",   # modelo en tools/piper/voices/
    [string] $LengthScale = "1.05",                # Piper: >1 mas despacio, <1 mas rapido
    [switch] $SinCompresion,         # desactiva compresor/limitador (solo filtros)
    [switch] $SoloWav                # solo genera tools/out/<Nombre>.wav (para escuchar muestras)
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Speech

$root    = Split-Path -Parent $PSScriptRoot
$outDir  = Join-Path $PSScriptRoot "out"
$clipDir = Join-Path $root "clips"   # luego: tools/empaquetar_clips.py -> particion "clips"
New-Item -ItemType Directory -Force $outDir, $clipDir | Out-Null

$ident   = ($Nombre.ToUpper() -replace '[^A-Z0-9_]', '_')
$rawWav  = Join-Path $outDir "$ident.raw.wav"
$wavPath = Join-Path $outDir "$ident.wav"
$cppPath = Join-Path $clipDir ("clip_" + $ident.ToLower() + ".cpp")

# ---- 1. Sintesis (SAPI de Windows, Piper neuronal o Gemini) -------------------
if ($Motor -eq "live") {
    . (Join-Path $PSScriptRoot "gemini_api.ps1")
    $best = $null; $bestSim = -1
    for ($try = 0; $try -lt 4; $try++) {
        $r = Invoke-GeminiLiveSay $Texto $VozGemini
        $sim = Get-TextSimilarity $Texto $r.Said
        if ($sim -gt $bestSim -and $r.Pcm.Length -gt 0) { $best = $r; $bestSim = $sim }
        if ($sim -ge 0.85) { break }
        Write-Host ("    (reintento: leyo '{0}', parecido {1:P0})" -f $r.Said, $sim)
    }
    if (-not $best) { throw "Live: sin audio para $Nombre" }
    if ($bestSim -lt 0.85) { Write-Host ("    AVISO: {0} quedo con parecido {1:P0}: '{2}'" -f $Nombre, $bestSim, $best.Said) }
    [System.IO.File]::WriteAllBytes($rawWav, (New-WavBytes $best.Pcm 24000))
} elseif ($Motor -eq "gemini") {
    . (Join-Path $PSScriptRoot "gemini_api.ps1")
    $models = @("gemini-3.8-flash-lite-tts", "gemini-3.8-flash-tts")
    $txtJson = ConvertTo-Json $Texto
    $body = '{"contents":[{"role":"user","parts":[{"text":' + $txtJson + '}]}],"generationConfig":{"responseModalities":["AUDIO"],' +
            '"speechConfig":{"voiceConfig":{"prebuiltVoiceConfig":{"voiceName":"' + $VozGemini + '"}}}}}'
    $audio = $null
    for ($try = 0; $try -lt 8 -and -not $audio; $try++) {
        $m = $models[$try % 2]
        $r = Invoke-Gemini -Path "models/${m}:generateContent" -Body $body -TimeoutSec 180
        if ($r.Status -eq 200) { $audio = Get-GeminiAudioBytes $r.Body; break }
        if ($r.Status -eq 429) {
            $d = [regex]::Match($r.Body, '"retryDelay"\s*:\s*"(\d+)').Groups[1].Value
            if ($try % 2 -eq 1) { $w = if ($d) { [int]$d + 2 } else { 30 }; Start-Sleep -Seconds $w }   # los dos modelos al limite
            continue
        }
        throw "Gemini TTS HTTP $($r.Status): $($r.Body.Substring(0, [Math]::Min(300, $r.Body.Length)))"
    }
    if (-not $audio) { throw "Gemini TTS: limite de peticiones agotado" }
    $bytesG = $audio.Bytes
    if ([Text.Encoding]::ASCII.GetString($bytesG, 0, 4) -ne "RIFF") { $bytesG = New-WavBytes $bytesG 24000 }
    [System.IO.File]::WriteAllBytes($rawWav, $bytesG)
} elseif ($Motor -eq "piper") {
    $pdir  = Join-Path $PSScriptRoot "piper"
    $exe   = Join-Path $pdir "bin\piper\piper.exe"
    $model = Join-Path $pdir "voices\$VozPiper.onnx"
    if (-not (Test-Path $exe))   { throw "No existe $exe" }
    if (-not (Test-Path $model)) { throw "No existe el modelo $model" }
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName  = $exe
    $psi.Arguments = "--model `"$model`" --output_file `"$rawWav`" --length_scale $LengthScale --sentence_silence 0.25"
    $psi.WorkingDirectory       = Split-Path $exe
    $psi.RedirectStandardInput  = $true
    $psi.RedirectStandardError  = $true
    $psi.UseShellExecute        = $false
    $proc = [System.Diagnostics.Process]::Start($psi)
    $sw = New-Object System.IO.StreamWriter($proc.StandardInput.BaseStream, (New-Object System.Text.UTF8Encoding($false)))
    $sw.WriteLine($Texto); $sw.Close()
    $perr = $proc.StandardError.ReadToEnd()
    $proc.WaitForExit()
    if ($proc.ExitCode -ne 0 -or -not (Test-Path $rawWav)) {
        if ($proc.ExitCode -eq -1073741515) {
            throw "Piper no arranca: falta el runtime de Visual C++. Instala: winget install Microsoft.VCRedist.2015+.x64"
        }
        throw "Piper fallo (codigo $($proc.ExitCode)): $perr"
    }
} else {
    $synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
    $synth.SelectVoice($Voz)
    $synth.Rate = $Velocidad
    $fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(22050,
            [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,
            [System.Speech.AudioFormat.AudioChannel]::Mono)
    $synth.SetOutputToWaveFile($rawWav, $fmt)
    $escaped = [System.Security.SecurityElement]::Escape($Texto)
    $ssml = "<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='es-ES'>" +
            "<prosody pitch='$Tono'>$escaped</prosody></speak>"
    $synth.SpeakSsml($ssml)
    $synth.SetOutputToNull()
    $synth.Dispose()
}

# ---- 2. Leer el WAV (cualquier frecuencia) y remuestrear a 16 kHz ------------
if (-not ("VozWav" -as [type])) {
Add-Type -TypeDefinition @"
using System;
public static class VozWav {
    // Devuelve las muestras mono a 16 kHz (enteros 16 bit) de un WAV PCM 16 bit.
    public static int[] Read16k(byte[] b, out int srcRate) {
        int pos = 12, off = -1, len = 0, ch = 1, bits = 16; srcRate = 16000;
        while (pos < b.Length - 8) {
            string id = System.Text.Encoding.ASCII.GetString(b, pos, 4);
            int l = BitConverter.ToInt32(b, pos + 4);
            if (id == "fmt ") { ch = BitConverter.ToInt16(b, pos + 10); srcRate = BitConverter.ToInt32(b, pos + 12); bits = BitConverter.ToInt16(b, pos + 22); }
            if (id == "data") { off = pos + 8; len = Math.Min(l, b.Length - off); break; }
            pos += 8 + l + (l % 2);
        }
        if (off < 0 || bits != 16) throw new Exception("WAV no soportado (se espera PCM 16 bit)");
        int n = len / (2 * ch);
        double[] x = new double[n];
        for (int i = 0; i < n; i++) {
            double acc = 0;
            for (int c = 0; c < ch; c++) acc += BitConverter.ToInt16(b, off + 2 * (i * ch + c));
            x[i] = acc / ch;
        }
        if (srcRate == 16000) { int[] o0 = new int[n]; for (int i = 0; i < n; i++) o0[i] = (int)x[i]; return o0; }
        // Windowed-sinc (Blackman), corte a 7.2 kHz para no producir aliasing
        double ratio = (double)srcRate / 16000.0, fc = 7200.0 / srcRate;   // normalizado a la entrada
        int half = 32;
        int m = (int)(n / ratio);
        int[] o = new int[m];
        for (int j = 0; j < m; j++) {
            double t = j * ratio; int c0 = (int)Math.Floor(t);
            double acc = 0, wsum = 0;
            for (int k = c0 - half + 1; k <= c0 + half; k++) {
                if (k < 0 || k >= n) continue;
                double d = t - k, u = 2 * fc * d;
                double sinc = Math.Abs(u) < 1e-9 ? 1.0 : Math.Sin(Math.PI * u) / (Math.PI * u);
                double w = 0.42 + 0.5 * Math.Cos(Math.PI * d / half) + 0.08 * Math.Cos(2 * Math.PI * d / half);
                double h = sinc * w; acc += x[k] * h; wsum += h;
            }
            double v = wsum != 0 ? acc / wsum : 0;
            o[j] = (int)Math.Max(-32768, Math.Min(32767, Math.Round(v)));
        }
        return o;
    }
}
"@
}
$bytes = [System.IO.File]::ReadAllBytes($rawWav)
$srcRate = 0
$s = [VozWav]::Read16k($bytes, [ref]$srcRate)
$n = $s.Length

# ---- 3. Recortar silencios (umbral -40 dBFS) dejando 40 ms de margen ---------
$thr = 328; $first = 0; $last = $n - 1
while ($first -lt $n -and [Math]::Abs($s[$first]) -lt $thr) { $first++ }
while ($last -gt $first -and [Math]::Abs($s[$last]) -lt $thr) { $last-- }
$first = [Math]::Max(0, $first - 640); $last = [Math]::Min($n - 1, $last + 640)

# ---- 4. Procesado "voz para altavoz pequeno" (C# para que sea rapido) -------
#   a) paso alto 170 Hz, 24 dB/oct : quita graves que saturan el altavoz
#   b) paso bajo 6.5 kHz           : suaviza la aspereza de las "s"
#      + realce de presencia +4 dB a 3 kHz (se entiende mejor)
#   c) compresor 4:1 (umbral -30 dB): iguala silabas fuertes y debiles
#   d) limitador con anticipacion  : recorta picos sueltos sin distorsion
#   e) normaliza el pico a -1 dBFS : maximo nivel sin saturar nunca
if (-not ("VozDsp" -as [type])) {
Add-Type -TypeDefinition @"
using System;
public static class VozDsp {
    static void Biquad(double[] x, double b0, double b1, double b2, double a1, double a2) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (int i = 0; i < x.Length; i++) {
            double v = x[i], y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = v; y2 = y1; y1 = y; x[i] = y;
        }
    }
    static void HighPass(double[] x, double fs, double f) {
        double w = 2 * Math.PI * f / fs, c = Math.Cos(w), al = Math.Sin(w) / (2 * 0.7071), a0 = 1 + al;
        Biquad(x, (1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - al) / a0);
    }
    static void LowPass(double[] x, double fs, double f) {
        double w = 2 * Math.PI * f / fs, c = Math.Cos(w), al = Math.Sin(w) / (2 * 0.7071), a0 = 1 + al;
        Biquad(x, (1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - al) / a0);
    }
    static void Peaking(double[] x, double fs, double f, double q, double gainDb) {
        double A = Math.Pow(10, gainDb / 40), w = 2 * Math.PI * f / fs, c = Math.Cos(w), al = Math.Sin(w) / (2 * q);
        double a0 = 1 + al / A;
        Biquad(x, (1 + al * A) / a0, -2 * c / a0, (1 - al * A) / a0, -2 * c / a0, (1 - al / A) / a0);
    }
    static double Peak(double[] x) { double p = 1e-9; foreach (double v in x) p = Math.Max(p, Math.Abs(v)); return p; }
    static void Scale(double[] x, double k) { for (int i = 0; i < x.Length; i++) x[i] *= k; }
    // Nivel RMS (dBFS) solo de las partes con voz
    public static double ActiveRmsDb(double[] x) {
        double s = 0; int n = 0;
        foreach (double v in x) if (Math.Abs(v) > 0.03) { s += v * v; n++; }
        return n == 0 ? -99 : 10 * Math.Log10(s / n);
    }
    static void Compress(double[] x, double fs, double thrDb, double ratio) {
        double att = Math.Exp(-1 / (0.005 * fs)), rel = Math.Exp(-1 / (0.12 * fs)), env = 0;
        for (int i = 0; i < x.Length; i++) {
            double p = x[i] * x[i];
            env = p > env ? att * env + (1 - att) * p : rel * env + (1 - rel) * p;
            double lev = 10 * Math.Log10(env + 1e-12);
            if (lev > thrDb) x[i] *= Math.Pow(10, ((thrDb + (lev - thrDb) / ratio) - lev) / 20);
        }
    }
    static void Limit(double[] x, double fs, double ceil) {
        int n = x.Length, look = (int)(0.002 * fs);
        double[] g = new double[n];
        for (int i = 0; i < n; i++) { double a = Math.Abs(x[i]); g[i] = a > ceil ? ceil / a : 1.0; }
        double rel = Math.Exp(-1 / (0.008 * fs)), att = Math.Exp(-1 / (0.0005 * fs)), cur = 1;
        for (int i = 0; i < n; i++) {
            double mn = 1; int e = Math.Min(n - 1, i + look);
            for (int k = i; k <= e; k++) if (g[k] < mn) mn = g[k];
            cur = mn < cur ? att * cur + (1 - att) * mn : rel * cur + (1 - rel) * mn;
            x[i] *= cur;
        }
    }
    public static short[] Process(int[] s, int first, int last, double fs, bool compress, out string info) {
        int n = last - first + 1;
        double[] x = new double[n];
        for (int i = 0; i < n; i++) x[i] = s[first + i] / 32768.0;
        Scale(x, 1 / Peak(x));
        double before = ActiveRmsDb(x);
        HighPass(x, fs, 170); HighPass(x, fs, 170); LowPass(x, fs, 6500);
        Peaking(x, fs, 3000, 1.0, 4.0);   // presencia: inteligibilidad en altavoz pequeno
        if (compress) {
            Scale(x, 1 / Peak(x));
            Compress(x, fs, -30, 4);
            Scale(x, 1 / Peak(x));
            Limit(x, fs, 0.5);   // picos sueltos -6 dB
        }
        int fade = (int)(0.005 * fs);
        for (int i = 0; i < fade && i < n; i++) { double k = (double)i / fade; x[i] *= k; x[n - 1 - i] *= k; }
        Scale(x, 0.891 / Peak(x));   // -1 dBFS
        double after = ActiveRmsDb(x);
        short[] o = new short[n];
        for (int i = 0; i < n; i++) o[i] = (short)Math.Max(-32768, Math.Min(32767, Math.Round(x[i] * 32767)));
        info = String.Format("RMS voz (con pico a 0 dBFS): {0:F1} dB -> {1:F1} dB  (+{2:F1} dB de volumen percibido)", before, after + 1.0, after + 1.0 - before);
        return o;
    }
}
"@
}
$info = ""
$pcm = [VozDsp]::Process($s, $first, $last, 16000.0, -not $SinCompresion, [ref]$info)
$count = $pcm.Length
$gain = 1.0

# ---- 5. WAV final para escucharlo en el PC ----------------------------------
$ms = New-Object System.IO.MemoryStream
$w  = New-Object System.IO.BinaryWriter($ms)
$w.Write([Text.Encoding]::ASCII.GetBytes("RIFF")); $w.Write([int](36 + 2 * $count))
$w.Write([Text.Encoding]::ASCII.GetBytes("WAVEfmt ")); $w.Write([int]16)
$w.Write([int16]1); $w.Write([int16]1); $w.Write([int]16000); $w.Write([int]32000)
$w.Write([int16]2); $w.Write([int16]16)
$w.Write([Text.Encoding]::ASCII.GetBytes("data")); $w.Write([int](2 * $count))
foreach ($v in $pcm) { $w.Write($v) }
$w.Flush(); [System.IO.File]::WriteAllBytes($wavPath, $ms.ToArray()); $w.Dispose()
Remove-Item $rawWav

if ($SoloWav) { Write-Host ("OK  {0}: {1:N2} s -> {2}" -f $ident, ($count / 16000.0), $wavPath); exit 0 }

# ---- 6. Archivo C++ con el audio incrustado (va a Flash, no a RAM) ----------
$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine("// GENERADO por tools/generar_voz.ps1 - no editar a mano.")
[void]$sb.AppendLine("// Texto : $($Texto -replace '[\r\n]', ' ')")
$vozDesc = if ($Motor -eq "piper") { "Piper $VozPiper (length_scale $LengthScale)" } elseif ($Motor -eq "gemini" -or $Motor -eq "live") { "Gemini $VozGemini ($Motor)" } else { "$Voz (velocidad $Velocidad, tono $Tono)" }
[void]$sb.AppendLine("// Voz   : $vozDesc, origen $srcRate Hz -> 16000 Hz")
[void]$sb.AppendLine("// Audio : $count muestras, 16000 Hz, 16 bit, mono ($([Math]::Round($count / 16.0)) ms)")
[void]$sb.AppendLine('#include "voice_clips.h"')
[void]$sb.AppendLine("")
[void]$sb.AppendLine("static const int16_t SAMPLES[$count] = {")
for ($i = 0; $i -lt $count; $i += 16) {
    $end = [Math]::Min($count, $i + 16) - 1
    [void]$sb.AppendLine("    " + (($pcm[$i..$end] | ForEach-Object { $_.ToString() }) -join ", ") + ",")
}
[void]$sb.AppendLine("};")
[void]$sb.AppendLine("")
$txt = ($Texto -replace '\\', '\\' -replace '"', '\"' -replace '[\r\n]', ' ')
[void]$sb.AppendLine("const audio::Clip CLIP_$ident = { SAMPLES, $count, `"$txt`" };")
[System.IO.File]::WriteAllText($cppPath, $sb.ToString(), (New-Object System.Text.UTF8Encoding($false)))

Write-Host ("OK  {0}: {1} muestras ({2:N2} s)" -f $ident, $count, ($count / 16000.0))
Write-Host "    $info"
Write-Host "    WAV : $wavPath"
Write-Host "    C++ : $cppPath"
Write-Host "    Declara en include/voice_clips.h:  extern const audio::Clip CLIP_$ident;"
