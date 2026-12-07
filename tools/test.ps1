# Builds the bridge and runs the HTTP integration tests (no real AI calls, no sound).
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
Push-Location $projectRoot
try {
    & dotnet build pc/WalkieBridge -c Release
    if ($LASTEXITCODE -ne 0) { throw 'dotnet build failed.' }
    & python tests/integration.py
    if ($LASTEXITCODE -ne 0) { throw 'The integration tests failed.' }
} finally { Pop-Location }
