using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using WalkieBridge;

if (args.Contains("--help"))
{
    Console.WriteLine("""
        AI Walkie-Talkie bridge (.NET 10)
        WALKIE_TOKEN         Token shared with the device (16-128 ASCII characters, no spaces)
        OPENAI_API_KEY       Transcription and, with the openai provider, the conversation
        WALKIE_PROVIDER      openai | codex | claude (Claude Code)
        WALKIE_WORKSPACE     Working folder of the agent
        WALKIE_AGENT_WRITE   false: read only; true: the agent may change files and run commands
        WALKIE_LANGUAGE      Language of the transcription and of the Windows voice (en, es...)
        WALKIE_DEMO          true: no AI, answers with a fixed text and two tones
        WALKIE_PLAYBACK      false: never play sound on the PC (tests)
        WALKIE_STT_MODEL     gpt-transcribe
        WALKIE_CHAT_MODEL    gpt-6.2-sol
        WALKIE_VOICE         Name of an installed Windows voice (optional)
        WALKIE_CODEX_PATH    Codex executable or script (optional)
        WALKIE_CLAUDE_PATH   Claude Code executable or script (optional)
        ASPNETCORE_URLS      http://0.0.0.0:5058
        """);
    return;
}
var settings = Settings.Load();
var builder = WebApplication.CreateBuilder(args);
builder.WebHost.UseUrls(Environment.GetEnvironmentVariable("ASPNETCORE_URLS") ?? "http://0.0.0.0:5058");
builder.WebHost.ConfigureKestrel(k =>
{
    k.Limits.MaxRequestBodySize = Settings.MaxInput;
    k.Limits.MinRequestBodyDataRate = null; // A recording arrives at microphone speed.
});
builder.Services.AddSingleton(settings);
builder.Services.AddSingleton<Speech>();
builder.Services.AddHttpClient<Assistant>(client => { client.BaseAddress = settings.ApiBase; client.Timeout = Timeout.InfiniteTimeSpan; });
var app = builder.Build();
var gate = new SemaphoreSlim(1, 1);
var history = new List<Message>();
string? session = null;
var audioSync = new object();
string? audioId = null;
byte[]? lastAudio = null;
DateTimeOffset audioExpires = DateTimeOffset.MinValue;
byte[] tokenHash = SHA256.HashData(Encoding.UTF8.GetBytes(settings.Token));

app.Use(async (context, next) =>
{
    context.Response.Headers.CacheControl = "no-store";
    if (context.Request.Path.StartsWithSegments("/api"))
    {
        string token = context.Request.Headers["X-Device-Token"].ToString();
        if (token.Length > 128 || !CryptographicOperations.FixedTimeEquals(tokenHash, SHA256.HashData(Encoding.UTF8.GetBytes(token))))
        { context.Response.StatusCode = 401; return; }
    }
    await next(context);
});

app.MapGet("/", () => Results.Text("AI Walkie-Talkie bridge. Status: /health. Setup and usage: README.md.", "text/plain"));
app.MapGet("/health", () => Results.Json(new { status = "ok", provider = settings.Demo ? "demo" : settings.Provider, input_rate = Settings.InputRate, output_rate = Settings.OutputRate }));

app.MapGet("/api/audio/{id}", (string id) =>
{
    lock (audioSync)
        return id == audioId && lastAudio is not null && audioExpires > DateTimeOffset.UtcNow
            ? Results.Bytes(lastAudio, "application/octet-stream") : Results.NotFound();
});

app.MapDelete("/api/conversation", async (Speech speech, CancellationToken ct) =>
{
    if (!await gate.WaitAsync(0, ct)) return Results.StatusCode(409);
    try
    {
        history.Clear(); session = null; speech.Stop();
        lock (audioSync) { lastAudio = null; audioId = null; }
        return Results.NoContent();
    }
    finally { gate.Release(); }
});

app.MapPost("/api/turn", async (HttpContext context, Assistant assistant, Speech speech) =>
{
    if (context.Request.ContentType != "application/octet-stream") return Results.StatusCode(415);
    string output = context.Request.Headers["X-Audio-Output"].ToString();
    if (output is not ("pc" or "device")) return Results.Problem("X-Audio-Output must be pc or device.", statusCode: 400);
    if (!await gate.WaitAsync(0, context.RequestAborted)) return Results.StatusCode(409);
    using var timeout = CancellationTokenSource.CreateLinkedTokenSource(context.RequestAborted);
    timeout.CancelAfter(TimeSpan.FromSeconds(240));
    var started = DateTimeOffset.UtcNow;
    try
    {
        speech.Stop();
        // The entire utterance is kept on the PC, never in the limited RAM of the device.
        byte[] pcm = await Audio.ReadLimited(context.Request.Body, Settings.MaxInput, timeout.Token);
        if (pcm.Length < Settings.InputRate / 2 || (pcm.Length & 1) != 0) return Results.StatusCode(400);
        if (Audio.Silent(pcm)) return Results.StatusCode(422);
        Answer answer = await assistant.Answer(pcm, history, session, timeout.Token);
        // Persist agent session even if later synthesis fails: its work may have completed.
        session = answer.Session;
        byte[] responseAudio = await speech.Synthesize(answer.Reply, timeout.Token);
        history.Add(new("user", answer.Transcript)); history.Add(new("assistant", answer.Reply));
        if (history.Count > 12) history.RemoveRange(0, history.Count - 12);
        string id = Guid.NewGuid().ToString("N");
        lock (audioSync) { audioId = id; lastAudio = responseAudio; audioExpires = DateTimeOffset.UtcNow.AddMinutes(5); }
        app.Logger.LogInformation("Turn answered in {Seconds:0.0} s ({Provider}, voice on the {Output})",
            (DateTimeOffset.UtcNow - started).TotalSeconds, settings.Demo ? "demo" : settings.Provider, output);
        if (output == "pc") context.Response.OnCompleted(() => { speech.Play(responseAudio); return Task.CompletedTask; });
        // Explicit length lets the small MCU parse the response without buffering chunked JSON.
        return Results.Bytes(JsonSerializer.SerializeToUtf8Bytes(new
        {
            transcript = Audio.Clip(answer.Transcript, 200), reply = answer.Reply,
            audio_path = "/api/audio/" + id, sample_rate = Settings.OutputRate,
            audio_bytes = responseAudio.Length, output
        }), "application/json");
    }
    catch (AudioLimitException) { return Results.StatusCode(413); }
    catch (BadHttpRequestException e) { return Results.StatusCode(e.StatusCode); }
    catch (NoSpeechException) { return Results.StatusCode(422); }
    catch (OperationCanceledException) { return Results.StatusCode(context.RequestAborted.IsCancellationRequested ? 499 : 504); }
    catch (Exception e) when (e is ProviderException or HttpRequestException or JsonException or KeyNotFoundException or InvalidOperationException or IOException)
    {
        // Never log prompts, recordings, keys, or the CLI's output.
        app.Logger.LogWarning("Turn failed: {Type}. {Detail}", e.GetType().Name, e is ProviderException ? e.Message : "Check the connection and the configuration.");
        return Results.Problem("The AI provider or the Windows voice failed. See the bridge console.", statusCode: 502);
    }
    finally { gate.Release(); }
});
// The device needs the LAN address of this PC (PC_HOST in secrets.h): print the candidates
app.Lifetime.ApplicationStarted.Register(() =>
{
    var addresses = System.Net.NetworkInformation.NetworkInterface.GetAllNetworkInterfaces()
        .Where(n => n.OperationalStatus == System.Net.NetworkInformation.OperationalStatus.Up &&
                    n.NetworkInterfaceType != System.Net.NetworkInformation.NetworkInterfaceType.Loopback)
        .SelectMany(n => n.GetIPProperties().UnicastAddresses)
        .Where(a => a.Address.AddressFamily == System.Net.Sockets.AddressFamily.InterNetwork)
        .Select(a => a.Address.ToString());
    app.Logger.LogInformation("Provider: {Provider}. Language: {Language}. PC_HOST for the device: {Addresses}",
        settings.Demo ? "demo" : settings.Provider, settings.Language, string.Join(", ", addresses));
});
await app.RunAsync();
