using System.Diagnostics;
using System.Text;

namespace WalkieBridge;

public static class ProcessRunner
{
    // Arguments and user prompts never pass through a command shell.
    public static async Task<string> Run(string executable, IEnumerable<string> args, string input,
        string cwd, int outputLimit, CancellationToken ct)
    {
        var start = Resolve(executable);
        foreach (string arg in args) start.ArgumentList.Add(arg);
        start.WorkingDirectory = cwd;
        start.UseShellExecute = false;
        start.CreateNoWindow = true;
        start.RedirectStandardInput = start.RedirectStandardOutput = start.RedirectStandardError = true;
        start.StandardInputEncoding = new UTF8Encoding(false);
        start.StandardOutputEncoding = start.StandardErrorEncoding = Encoding.UTF8;
        using var process = new Process { StartInfo = start };
        try { process.Start(); }
        catch (System.ComponentModel.Win32Exception) { throw new ProviderException($"Cannot start {Path.GetFileName(executable)}. Check that it is installed and on the PATH."); }
        using var kill = ct.Register(() => { try { if (!process.HasExited) process.Kill(entireProcessTree: true); } catch (InvalidOperationException) { } });
        Task<string> stdout = Read(process.StandardOutput, outputLimit, ct);
        Task<string> stderr = Read(process.StandardError, 32000, ct);
        try
        {
            await process.StandardInput.WriteAsync(input.AsMemory(), ct);
            process.StandardInput.Close();
            await process.WaitForExitAsync(ct);
            string result = await stdout;
            await stderr; // Drain both pipes, including noisy CLI diagnostics.
            if (process.ExitCode != 0) throw new ProviderException($"{Path.GetFileName(executable)} exited with code {process.ExitCode}. Check its installation, configuration and permissions.");
            return result;
        }
        finally
        {
            try { if (!process.HasExited) process.Kill(entireProcessTree: true); } catch (InvalidOperationException) { }
            // Observe reader failures when a process exits/cancels before its streams close.
            try { await Task.WhenAll(stdout, stderr); } catch (OperationCanceledException) { }
        }
    }

    private static async Task<string> Read(StreamReader reader, int limit, CancellationToken ct)
    {
        var result = new StringBuilder();
        char[] chunk = new char[4096];
        bool exceeded = false;
        int n;
        while ((n = await reader.ReadAsync(chunk.AsMemory(), ct)) > 0)
        {
            if (result.Length + n <= limit) result.Append(chunk, 0, n);
            else exceeded = true; // Keep draining to avoid a pipe deadlock.
        }
        if (exceeded) throw new ProviderException("The output of the process is too long.");
        return result.ToString();
    }

    private static ProcessStartInfo Resolve(string executable)
    {
        string path = executable;
        if (!Path.IsPathRooted(path) && !path.Contains(Path.DirectorySeparatorChar))
        {
            string[] extensions = OperatingSystem.IsWindows() ? [".exe", ".cmd", ".bat", ""] : [""];
            foreach (string dir in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(Path.PathSeparator))
            {
                string? found = extensions.Select(ext => Path.Combine(dir.Trim('"'), executable + ext)).FirstOrDefault(File.Exists);
                if (found is not null) { path = found; break; }
            }
        }
        string extension = Path.GetExtension(path).ToLowerInvariant();
        if (extension is ".cmd" or ".bat")
        {
            // npm's Windows shims need cmd.exe. Run their known JS entry directly instead.
            string package = Path.GetFileNameWithoutExtension(path).ToLowerInvariant() switch
            {
                "codex" => "@openai/codex/bin/codex.js",
                "claude" => "@anthropic-ai/claude-code/cli.js",
                _ => throw new ProviderException("Set the path to a native executable or a .js script, not to a custom .cmd file.")
            };
            path = Path.Combine(Path.GetDirectoryName(path)!, "node_modules", package.Replace('/', Path.DirectorySeparatorChar));
            if (!File.Exists(path)) throw new ProviderException("The npm entry point of the CLI was not found. Set WALKIE_CODEX_PATH or WALKIE_CLAUDE_PATH.");
            extension = ".js";
        }
        var result = new ProcessStartInfo(extension switch { ".js" => "node", ".py" => "python", _ => path });
        if (extension is ".js" or ".py") result.ArgumentList.Add(path);
        return result;
    }
}
