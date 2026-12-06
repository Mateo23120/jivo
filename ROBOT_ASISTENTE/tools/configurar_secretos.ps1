# =============================================================================
#  configurar_secretos.ps1 - Guarda la clave de Google AI Studio y el WiFi de
#  Jivo en include/secrets.h (este archivo NO se comparte: es solo tuyo).
#
#  Uso (desde la carpeta ROBOT_ASISTENTE):
#    powershell -ExecutionPolicy Bypass -File tools\configurar_secretos.ps1
#
#  Lo que escribes no se muestra en pantalla ni se imprime.
# =============================================================================
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$out  = Join-Path $root "include\secrets.h"

function Read-Secret([string]$prompt) {
    $sec  = Read-Host -Prompt $prompt -AsSecureString
    $bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($sec)
    try { return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr) }
    finally { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr) }
}
function Escape-C([string]$s) { return ($s -replace '\\', '\\' -replace '"', '\"') }

Write-Host ""
Write-Host "=== Configuracion de Jivo ===" -ForegroundColor Cyan
Write-Host "1) Clave de Google AI Studio (pegala y pulsa Enter; no se vera)."
$key = (Read-Secret "   Clave API").Trim()
if ($key.Length -lt 20) { Write-Host "La clave parece demasiado corta. No se guardo nada." -ForegroundColor Red; exit 1 }

$current = ""
try { $m = (netsh wlan show interfaces) | Select-String '^\s+SSID\s+:\s+(.+)$'; if ($m) { $current = $m[0].Matches[0].Groups[1].Value.Trim() } } catch {}
Write-Host ""
Write-Host "2) Red WiFi para Jivo (debe ser de 2.4 GHz)."
$ssid = Read-Host -Prompt ("   Nombre de la red" + $(if ($current) { " [Enter = $current]" } else { "" }))
if (-not $ssid) { $ssid = $current }
$pass = Read-Secret "   Contrasena del WiFi (no se vera)"

$txt = @"
#pragma once
// SECRETOS DE JIVO - generado por tools/configurar_secretos.ps1
// No compartas este archivo. Para cambiarlo, vuelve a ejecutar el script.
#define GEMINI_API_KEY "$(Escape-C $key)"
#define WIFI_SSID      "$(Escape-C $ssid)"
#define WIFI_PASS      "$(Escape-C $pass)"
"@
[System.IO.File]::WriteAllText($out, $txt, (New-Object System.Text.UTF8Encoding($false)))
$key = $null; $pass = $null
Write-Host ""
Write-Host "Listo: guardado en include\secrets.h" -ForegroundColor Green
Write-Host "Ya puedes cerrar esta pestana y avisar en el chat."
