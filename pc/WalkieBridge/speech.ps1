param([ValidateSet('synth', 'play')][string]$Mode = 'synth')
$ErrorActionPreference = 'Stop'
[Console]::InputEncoding = New-Object System.Text.UTF8Encoding($false)
[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
$request = [Console]::In.ReadToEnd() | ConvertFrom-Json
if ($Mode -eq 'play') {
    $stream = New-Object System.IO.MemoryStream(,[Convert]::FromBase64String($request.wav))
    $player = New-Object System.Media.SoundPlayer($stream)
    try { $player.PlaySync() } finally { $player.Dispose(); $stream.Dispose() }
    exit 0
}
Add-Type -AssemblyName System.Speech
$synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
$wavePath = [System.IO.Path]::GetTempFileName()
try {
    if ($request.voice) {
        $synth.SelectVoice($request.voice)
    } else {
        try {
            $culture = [Globalization.CultureInfo]::GetCultureInfo($request.language)
            $synth.SelectVoiceByHints([System.Speech.Synthesis.VoiceGender]::NotSet,
                [System.Speech.Synthesis.VoiceAge]::NotSet, 0, $culture)
        } catch { } # Fall back to the installed default voice.
    }
    $format = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(
        24000, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,
        [System.Speech.AudioFormat.AudioChannel]::Mono)
    $synth.SetOutputToWaveFile($wavePath, $format)
    $synth.Speak([string]$request.text)
    $synth.SetOutputToNull()
    [Console]::Out.Write([Convert]::ToBase64String([System.IO.File]::ReadAllBytes($wavePath)))
} finally {
    $synth.Dispose()
    Remove-Item -LiteralPath $wavePath -ErrorAction SilentlyContinue
}
