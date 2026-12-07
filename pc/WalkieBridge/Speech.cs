using System.Text.Json;

namespace WalkieBridge;

public sealed class Speech(Settings settings, ILogger<Speech> logger) : IDisposable
{
    private readonly object sync = new();
    private CancellationTokenSource? playback;

    public async Task<byte[]> Synthesize(string text, CancellationToken ct)
    {
        if (settings.Demo) return Audio.Tone();
        if (!OperatingSystem.IsWindows()) throw new ProviderException("The voice of this bridge needs Windows. The demo mode works on other systems.");
        string json = JsonSerializer.Serialize(new { text, voice = settings.Voice, language = settings.Language });
        string result = await ProcessRunner.Run("powershell.exe", ScriptArgs("synth"), json,
            AppContext.BaseDirectory, Settings.MaxOutput * 2, ct);
        try { return Audio.FromWav(Convert.FromBase64String(result.Trim())); }
        catch (FormatException) { throw new ProviderException("Invalid output from the Windows speech synthesizer."); }
    }

    public void Play(byte[] pcm)
    {
        if (!settings.Playback) return;
        if (!OperatingSystem.IsWindows()) { logger.LogWarning("Playing on the PC needs Windows."); return; }
        CancellationTokenSource source;
        lock (sync)
        {
            playback?.Cancel();
            playback = source = new CancellationTokenSource(TimeSpan.FromSeconds(60));
        }
        _ = PlayCore(pcm, source);
    }

    private async Task PlayCore(byte[] pcm, CancellationTokenSource source)
    {
        try
        {
            string input = JsonSerializer.Serialize(new { wav = Convert.ToBase64String(Audio.Wav(pcm, Settings.OutputRate)) });
            await ProcessRunner.Run("powershell.exe", ScriptArgs("play"), input, AppContext.BaseDirectory, 4000, source.Token);
        }
        catch (OperationCanceledException) { }
        catch (Exception e) { logger.LogWarning("Could not play the answer on the PC: {Message}", e.Message); }
        finally
        {
            lock (sync) { if (ReferenceEquals(playback, source)) playback = null; }
            source.Dispose();
        }
    }

    public void Stop()
    {
        lock (sync) { playback?.Cancel(); }
    }

    private static string[] ScriptArgs(string mode) =>
        ["-NoLogo", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", Path.Combine(AppContext.BaseDirectory, "speech.ps1"), "-Mode", mode];
    public void Dispose() => Stop();
}
