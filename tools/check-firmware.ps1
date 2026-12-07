# Compiles the firmware with the example secrets, without touching your secrets.h.
#   ./tools/check-firmware.ps1                         M5StickC Plus, voice on the PC
#   ./tools/check-firmware.ps1 -Hat                    M5StickC Plus with a HAT SPK2
#   ./tools/check-firmware.ps1 -Board m5stack_core2    M5Stack Core2
param([string]$ArduinoCli = 'arduino-cli', [string]$Board = 'm5stack_stickc_plus', [switch]$Hat)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$variant = $Board + $(if ($Hat) { '-hat' } else { '' })
$checkRoot = Join-Path $projectRoot ('build/firmware-' + $variant)
$sketch = Join-Path $checkRoot 'AIWalkieTalkie'
New-Item -ItemType Directory -Force -Path $sketch | Out-Null
Get-ChildItem -LiteralPath (Join-Path $projectRoot 'AIWalkieTalkie') -File |
    Where-Object { $_.Extension -in '.ino', '.h', '.cpp' -and $_.Name -ne 'secrets.h' } |
    Copy-Item -Destination $sketch -Force
Copy-Item -LiteralPath (Join-Path $sketch 'secrets.example.h') -Destination (Join-Path $sketch 'secrets.h') -Force
$flags = if ($Hat) { @('--build-property', 'compiler.cpp.extra_flags=-DUSE_HAT_SPK2=1') } else { @() }
& $ArduinoCli compile --fqbn "esp32:esp32:$Board" --warnings default @flags --build-path (Join-Path $checkRoot 'out') $sketch
if ($LASTEXITCODE -ne 0) { throw "The firmware did not compile ($variant)." }
