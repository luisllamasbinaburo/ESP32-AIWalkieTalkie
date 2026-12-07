namespace WalkieBridge;

public sealed record Settings
{
    public const int InputRate = 16000;
    public const int OutputRate = 24000;
    public const int MaxInput = InputRate * 2 * 20;
    public const int MaxOutput = OutputRate * 2 * 45;
    public string Token { get; init; } = "";
    public string ApiKey { get; init; } = "";
    public string Provider { get; init; } = "openai";
    public string SttModel { get; init; } = "gpt-transcribe";
    public string ChatModel { get; init; } = "gpt-6.2-sol";
    public string Language { get; init; } = "en";
    public string Workspace { get; init; } = Environment.CurrentDirectory;
    public string CodexPath { get; init; } = "codex";
    public string ClaudePath { get; init; } = "claude";
    public bool AgentWrite { get; init; }
    public bool Demo { get; init; }
    public bool Playback { get; init; } = true;
    public string Voice { get; init; } = "";
    public Uri ApiBase { get; init; } = new("https://api.openai.com/v1/");
    public string Instructions { get; init; } =
        "Answer in the language the user speaks, in one or two sentences and at most 400 characters. " +
        "The answer is read aloud and shown on a small screen: no Markdown, code or lists. " +
        "Say exactly what you did or found out. Never make up results.";

    public static Settings Load()
    {
        string Env(string key, string fallback = "") => Environment.GetEnvironmentVariable(key) is { Length: > 0 } s ? s : fallback;
        var s = new Settings
        {
            Token = Env("WALKIE_TOKEN"), ApiKey = Env("OPENAI_API_KEY"),
            Provider = Env("WALKIE_PROVIDER", "openai").ToLowerInvariant(),
            SttModel = Env("WALKIE_STT_MODEL", "gpt-transcribe"),
            ChatModel = Env("WALKIE_CHAT_MODEL", "gpt-6.2-sol"),
            Language = Env("WALKIE_LANGUAGE", "en"), Voice = Env("WALKIE_VOICE"),
            Workspace = Path.GetFullPath(Env("WALKIE_WORKSPACE", Environment.CurrentDirectory)),
            CodexPath = Env("WALKIE_CODEX_PATH", "codex"), ClaudePath = Env("WALKIE_CLAUDE_PATH", "claude"),
            AgentWrite = Env("WALKIE_AGENT_WRITE", "false").Equals("true", StringComparison.OrdinalIgnoreCase),
            Demo = Env("WALKIE_DEMO", "false").Equals("true", StringComparison.OrdinalIgnoreCase),
            Playback = !Env("WALKIE_PLAYBACK", "true").Equals("false", StringComparison.OrdinalIgnoreCase),
            ApiBase = new Uri(Env("WALKIE_API_BASE", "https://api.openai.com/v1/")),
            Instructions = Env("WALKIE_INSTRUCTIONS", new Settings().Instructions)
        };
        if (s.Token.Length is < 16 or > 128 || s.Token.Any(c => c < 33 || c > 126))
            throw new InvalidOperationException("Set WALKIE_TOKEN: 16 to 128 ASCII characters, no spaces.");
        if (s.Provider is not ("openai" or "codex" or "claude"))
            throw new InvalidOperationException("WALKIE_PROVIDER must be openai, codex or claude (Claude Code).");
        if (!s.Demo && string.IsNullOrWhiteSpace(s.ApiKey))
            throw new InvalidOperationException("OPENAI_API_KEY is missing: it is needed to transcribe. To try it without an API, set WALKIE_DEMO=true.");
        if (!Directory.Exists(s.Workspace)) throw new InvalidOperationException("The WALKIE_WORKSPACE folder does not exist.");
        if (!s.ApiBase.AbsoluteUri.EndsWith('/')) throw new InvalidOperationException("WALKIE_API_BASE must end with /.");
        if (s.ApiBase.Scheme != "https" && !(s.ApiBase.Scheme == "http" && s.ApiBase.IsLoopback))
            throw new InvalidOperationException("The API needs HTTPS. Plain HTTP is only allowed on localhost, for tests.");
        return s;
    }
}
