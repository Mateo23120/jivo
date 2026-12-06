# =============================================================================
#  subir_clips.ps1 - Graba las frases pregrabadas en la particion "clips".
#
#  Solo hace falta la primera vez (tras cambiar a la tabla con OTA) y cuando
#  se regeneren las frases (generar_todas.ps1). Va por cable USB; el firmware
#  se puede actualizar luego por WiFi sin tocar las frases.
#
#  Uso:  powershell -ExecutionPolicy Bypass -File tools\subir_clips.ps1 [-Puerto COM3]
# =============================================================================
param([string]$Puerto = "COM3")
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent

& py (Join-Path $PSScriptRoot "empaquetar_clips.py")
if ($LASTEXITCODE -ne 0) { throw "no se pudieron empaquetar las frases" }

$esptool = Join-Path $env:USERPROFILE ".platformio\packages\tool-esptool\esptool.exe"
if (-not (Test-Path $esptool)) { throw "no encuentro esptool (compila una vez con PlatformIO)" }
$bin = Join-Path $root "build_clips\clips.bin"

# 0x610000 = inicio de "clips" en partitions_jivo.csv
& $esptool --chip esp32s3 --port $Puerto -b 921600 write_flash 0x610000 $bin
if ($LASTEXITCODE -ne 0) { throw "fallo al grabar (¿puerto $Puerto ocupado por el monitor serie?)" }
Write-Host "`nFrases grabadas. Si el firmware se compilo despues de empaquetarlas, ya suenan."
