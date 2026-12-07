# Starts the PC bridge with the settings of config/local.ps1. -Demo needs no API key.
param([switch]$Demo)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$localConfig = Join-Path $projectRoot 'config/local.ps1'
if (Test-Path -LiteralPath $localConfig) { . $localConfig }
if ($Demo) {
    $env:WALKIE_DEMO = 'true'
    if (-not $env:WALKIE_TOKEN) { $env:WALKIE_TOKEN = 'change-this-example-token-123456' }
}
& dotnet run --project (Join-Path $projectRoot 'pc/WalkieBridge') -c Release --no-launch-profile
if ($LASTEXITCODE -ne 0) { throw 'The bridge could not start.' }
