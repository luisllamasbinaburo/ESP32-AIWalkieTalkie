using System.Net.Http.Headers;
using System.Text.Json;

namespace WalkieBridge;

public sealed record Message(string Role, string Content);
public sealed record Answer(string Transcript, string Reply, string? Session);

public sealed class Assistant(HttpClient http, Settings settings)
{
    public async Task<Answer> Answer(byte[] pcm, IReadOnlyList<Message> history, string? session, CancellationToken ct)
    {
        if (settings.Demo) return new("Microphone test", "Connection OK. The demo answers with two tones and does not ask any AI.", null);
        using var form = new MultipartFormDataContent();
        form.Add(new StringContent(settings.SttModel), "model");
        form.Add(new StringContent(settings.Language), settings.SttModel == "gpt-transcribe" ? "languages[]" : "language");
        var audio = new ByteArrayContent(Audio.Wav(pcm, Settings.InputRate));
        audio.Headers.ContentType = new MediaTypeHeaderValue("audio/wav");
        form.Add(audio, "file", "question.wav");
        using var transcription = await Send("audio/transcriptions", form, ct);
        string text = transcription.RootElement.GetProperty("text").GetString()?.Trim() ?? "";
        if (text.Length == 0) throw new NoSpeechException();
        text = Audio.Clip(text, 3000);

        if (settings.Provider != "openai") return await Agent(text, session, ct);
        var input = new List<object> { new { role = "developer", content = settings.Instructions + " You have no tools to act on the PC." } };
        input.AddRange(history.Select(m => (object)new { role = m.Role, content = m.Content }));
        input.Add(new { role = "user", content = text });
        using var response = await Send("responses", JsonContent.Create(new
        {
            model = settings.ChatModel, input, store = false, max_output_tokens = 2048
        }), ct);
        var texts = new List<string>();
        foreach (var item in response.RootElement.GetProperty("output").EnumerateArray())
            if (item.TryGetProperty("content", out var content))
                foreach (var part in content.EnumerateArray())
                    if (part.TryGetProperty("type", out var type) && type.GetString() == "output_text")
                        texts.Add(part.GetProperty("text").GetString() ?? "");
        string reply = string.Join(" ", texts).Trim();
        if (reply.Length == 0) throw new ProviderException("The model returned no text. Try another model or a larger output limit.");
        return new(text, Audio.Clip(reply, 400), null);
    }

    private async Task<Answer> Agent(string text, string? session, CancellationToken ct)
    {
        string prompt = settings.Instructions + "\n\nUser request: " + text;
        List<string> args;
        if (settings.Provider == "codex")
        {
            args = ["exec", "--sandbox", settings.AgentWrite ? "workspace-write" : "read-only", "--json", "--skip-git-repo-check"];
            if (session is not null) args.AddRange(["resume", session]);
            args.Add("-"); // Read the prompt on stdin, never interpolate voice into a shell command.
            string output = await ProcessRunner.Run(settings.CodexPath, args, prompt, settings.Workspace, 2_000_000, ct);
            string? reply = null, nextSession = session;
            bool failed = false;
            foreach (string line in output.Split('\n', StringSplitOptions.RemoveEmptyEntries))
            {
                using var doc = JsonDocument.Parse(line);
                var root = doc.RootElement;
                string? type = root.GetProperty("type").GetString();
                if (type == "thread.started") nextSession = root.GetProperty("thread_id").GetString();
                if (type is "turn.failed" or "error") failed = true;
                if (type == "item.completed" && root.TryGetProperty("item", out var item) &&
                    item.GetProperty("type").GetString() == "agent_message") reply = item.GetProperty("text").GetString();
            }
            if (failed || string.IsNullOrWhiteSpace(reply)) throw new ProviderException("Codex did not finish the turn. Check its login, permissions and configuration.");
            return new(text, Audio.Clip(reply, 400), nextSession);
        }

        args = ["-p", "--output-format", "json", "--permission-mode", "default"];
        if (session is not null) args.AddRange(["--resume", session]);
        args.AddRange(["--allowedTools", settings.AgentWrite ? "Read,Glob,Grep,Edit,Write,Bash" : "Read,Glob,Grep"]);
        if (!settings.AgentWrite) args.AddRange(["--disallowedTools", "Edit,Write,Bash"]);
        string result = await ProcessRunner.Run(settings.ClaudePath, args, prompt, settings.Workspace, 2_000_000, ct);
        using var parsed = JsonDocument.Parse(result);
        var data = parsed.RootElement;
        if (data.TryGetProperty("is_error", out var isError) && isError.GetBoolean()) throw new ProviderException("Claude Code returned an error.");
        string answer = data.GetProperty("result").GetString()?.Trim() ?? "";
        if (answer.Length == 0) throw new ProviderException("Claude Code returned no text.");
        return new(text, Audio.Clip(answer, 400), data.TryGetProperty("session_id", out var sid) ? sid.GetString() : session);
    }

    private async Task<JsonDocument> Send(string path, HttpContent content, CancellationToken ct)
    {
        using var request = new HttpRequestMessage(HttpMethod.Post, path) { Content = content };
        request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", settings.ApiKey);
        using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, ct);
        if (!response.IsSuccessStatusCode) throw new ProviderException($"OpenAI: HTTP {(int)response.StatusCode} on {path}.");
        return JsonDocument.Parse(await Audio.ReadLimited(await response.Content.ReadAsStreamAsync(ct), 2_000_000, ct));
    }
}
