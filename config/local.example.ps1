# Copy this file as config/local.ps1 (ignored by git) and fill in your values.
$env:WALKIE_TOKEN = 'change-this-example-token-123456'   # same as DEVICE_TOKEN in secrets.h
$env:OPENAI_API_KEY = 'YOUR_OPENAI_API_KEY'               # transcription (all providers)
$env:WALKIE_PROVIDER = 'openai'                           # openai | codex | claude (Claude Code)
$env:WALKIE_WORKSPACE = $PSScriptRoot + '/..'             # folder the agent works on (codex, claude)
$env:WALKIE_AGENT_WRITE = 'false'                         # true lets the agent edit files and run commands
$env:WALKIE_LANGUAGE = 'en'                               # en, es... transcription and Windows voice
$env:WALKIE_DEMO = 'false'
$env:ASPNETCORE_URLS = 'http://0.0.0.0:5058'
