# =============================================================================
#  configurar_secretos.ps1 - Guarda el WiFi, la direccion del servidor de Jivo
#  y el token del robot en include/secrets.h (este archivo NO va a git).
#
#  El robot ya NO lleva clave de IA: la clave de OpenAI esta solo en
#  servidor\.env. El token del robot se toma de DEVICE_TOKENS de ese archivo.
#
#  Uso (desde la carpeta ROBOT_ASISTENTE):
#    powershell -ExecutionPolicy Bypass -File tools\configurar_secretos.ps1
#
#  Lo que es secreto no se muestra en pantalla ni se imprime.
# =============================================================================
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$out  = Join-Path $root "include\secrets.h"
$envFile = Join-Path (Split-Path -Parent $root) "servidor\.env"

function Read-Secret([string]$prompt) {
    $sec  = Read-Host -Prompt $prompt -AsSecureString
    $bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($sec)
    try { return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr) }
    finally { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr) }
}
function Escape-C([string]$s) { return ($s -replace '\\', '\\' -replace '"', '\"') }

Write-Host ""
Write-Host "=== Configuracion de Jivo ===" -ForegroundColor Cyan

# 1) WiFi
$current = ""
try { $m = (netsh wlan show interfaces) | Select-String '^\s+SSID\s+:\s+(.+)$'; if ($m) { $current = $m[0].Matches[0].Groups[1].Value.Trim() } } catch {}
Write-Host "1) Red WiFi para Jivo (debe ser de 2.4 GHz)."
$ssid = Read-Host -Prompt ("   Nombre de la red" + $(if ($current) { " [Enter = $current]" } else { "" }))
if (-not $ssid) { $ssid = $current }
$pass = Read-Secret "   Contrasena del WiFi (no se vera)"

# 2) Servidor: por defecto, este PC en la red de casa
$ip = (Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue |
       Where-Object { $_.PrefixOrigin -in 'Dhcp','Manual' -and $_.IPAddress -notlike '169.*' -and $_.IPAddress -ne '127.0.0.1' } |
       Select-Object -First 1).IPAddress
$defUrl = if ($ip) { "ws://${ip}:8080/robot" } else { "" }
Write-Host ""
Write-Host "2) Direccion del servidor de Jivo (ws://IP:8080/robot en casa, wss://... en internet)."
$url = Read-Host -Prompt ("   Servidor" + $(if ($defUrl) { " [Enter = $defUrl]" } else { "" }))
if (-not $url) { $url = $defUrl }
if ($url -notmatch '^wss?://') { Write-Host "La direccion debe empezar por ws:// o wss://. No se guardo nada." -ForegroundColor Red; exit 1 }

# 3) Token del robot: el primero de DEVICE_TOKENS en servidor\.env
$token = ""
if (Test-Path $envFile) {
    $line = Get-Content $envFile | Where-Object { $_ -match '^DEVICE_TOKENS=' } | Select-Object -First 1
    if ($line) { $first = ($line -replace '^DEVICE_TOKENS=', '').Split(',')[0]; $token = $first.Substring($first.IndexOf(':') + 1).Trim() }
}
Write-Host ""
if ($token) { Write-Host "3) Token del robot: tomado de servidor\.env (no se muestra)." }
else        { $token = (Read-Secret "3) Token del robot (de DEVICE_TOKENS en servidor\.env)").Trim() }
if ($token.Length -lt 16) { Write-Host "El token parece demasiado corto. No se guardo nada." -ForegroundColor Red; exit 1 }

$txt = @"
#pragma once
// SECRETOS DE JIVO - generado por tools/configurar_secretos.ps1
// No compartas este archivo. Para cambiarlo, vuelve a ejecutar el script.
#define WIFI_SSID         "$(Escape-C $ssid)"
#define WIFI_PASS         "$(Escape-C $pass)"
#define JIVO_SERVER_URL   "$(Escape-C $url)"
#define JIVO_DEVICE_TOKEN "$(Escape-C $token)"
"@
[System.IO.File]::WriteAllText($out, $txt, (New-Object System.Text.UTF8Encoding($false)))
$pass = $null; $token = $null
Write-Host ""
Write-Host "Listo: guardado en include\secrets.h (servidor: $url)" -ForegroundColor Green
Write-Host "Ya puedes cerrar esta pestana y avisar en el chat."
