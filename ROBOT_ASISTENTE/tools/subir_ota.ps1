# =============================================================================
#  subir_ota.ps1 - Compila y envia el firmware a Jivo por WiFi (sin cable).
#
#  El PC y el robot deben estar en la misma red. La contrasena es la de
#  JIVO_OTA_PASSWORD en include/secrets.h (no se escribe en ningun otro sitio).
#  El firmware nuevo arranca "a prueba": si falla en el primer minuto, el robot
#  vuelve solo al anterior.
#
#  Uso:  powershell -ExecutionPolicy Bypass -File tools\subir_ota.ps1 [-Robot jivo.local | 192.168.x.y]
# =============================================================================
param([string]$Robot = "jivo.local")
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent

$secrets = Get-Content (Join-Path $root "include\secrets.h") -Raw
$m = [regex]::Match($secrets, '#define\s+JIVO_OTA_PASSWORD\s+"([^"]*)"')
if (-not $m.Success -or $m.Groups[1].Value.Length -lt 8) { throw "falta JIVO_OTA_PASSWORD (8+ letras) en include\secrets.h" }

$env:JIVO_OTA_PASS = $m.Groups[1].Value
try {
    Push-Location $root
    & py -m platformio run -e robot_ota -t upload --upload-port $Robot
    if ($LASTEXITCODE -ne 0) { throw "la actualizacion fallo (el robot sigue con su firmware actual)" }
} finally {
    Pop-Location
    Remove-Item Env:JIVO_OTA_PASS -ErrorAction SilentlyContinue
}
Write-Host "`nEnviado. Jivo se reinicia; mira el monitor serie: '[OTA] firmware nuevo aceptado' tras 60 s."
