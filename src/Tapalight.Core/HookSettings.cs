using System.Runtime.CompilerServices;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

[assembly: InternalsVisibleTo("Tapalight.Tests")]

namespace Tapalight.Core;

public enum AiApp { Claude, Codex }

public sealed class SettingsException(string message, Exception? inner = null) : Exception(message, inner);

/// <summary>
/// Adds and removes Tapalight's entries in Claude's settings.json and Codex's hooks.json.
/// Anything unexpected leaves the file untouched. Every change keeps a backup.
/// </summary>
public static class HookSettings
{
    public const string HookFileName = "tapalight-hook.exe";

    private static readonly string[] ClaudeEvents =
    [
        "SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PostToolUseFailure",
        "PermissionRequest", "PermissionDenied", "Notification", "Elicitation", "ElicitationResult", "Stop",
        "StopFailure", "SubagentStart", "SubagentStop", "Interrupt",
    ];

    private static readonly string[] CodexEvents =
    [
        "SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PermissionRequest", "Stop",
        "SubagentStart", "SubagentStop", "Interrupt",
    ];

    public static string FilePath(AiApp app, Func<string, string?> env, string home)
    {
        var (variable, folder, file) = app == AiApp.Claude
            ? ("CLAUDE_CONFIG_DIR", ".claude", "settings.json")
            : ("CODEX_HOME", ".codex", "hooks.json");
        var dir = env(variable);
        return Path.Combine(string.IsNullOrWhiteSpace(dir) ? Path.Combine(home, folder) : dir, file);
    }

    public static void Connect(string file, AiApp app, string hookExe) => Edit(file, root =>
    {
        Remove(root);
        if (root["hooks"] is not JsonObject hooks) root["hooks"] = hooks = new JsonObject();
        foreach (var name in app == AiApp.Claude ? ClaudeEvents : CodexEvents)
        {
            if (hooks[name] is not JsonArray groups) hooks[name] = groups = new JsonArray();
            groups.Add((JsonNode)new JsonObject { ["hooks"] = new JsonArray((JsonNode)Entry(app, hookExe)) });
        }
        return true;
    });

    public static void Disconnect(string file)
    {
        // A file that never mentions our program holds nothing to remove, however it is laid out.
        if (File.Exists(file) && Mentions(file)) Edit(file, Remove);
    }

    private static bool Mentions(string file)
    {
        try { return File.ReadAllText(file).Contains("tapalight-hook", StringComparison.OrdinalIgnoreCase); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            throw new SettingsException($"{file} could not be read: {e.Message}", e);
        }
    }

    public static bool IsConnected(string file)
    {
        try
        {
            if (!File.Exists(file)) return false;
            var (_, root, _) = Read(file);
            return Remove(root);
        }
        catch (SettingsException)
        {
            return false;
        }
    }

    private static JsonObject Entry(AiApp app, string exe)
    {
        if (app == AiApp.Claude)
            return new() { ["type"] = "command", ["command"] = exe, ["args"] = new JsonArray((JsonNode)"claude"), ["timeout"] = 5 };
        var line = CodexLine(exe);
        return new() { ["type"] = "command", ["command"] = line, ["commandWindows"] = line, ["timeout"] = 5 };
    }

    /// <summary>
    /// Codex runs this through a shell, which may be PowerShell or the Command Prompt. A quoted path
    /// followed by an argument is a syntax error in PowerShell, so a path that needs quotes goes through cmd.
    /// </summary>
    private static string CodexLine(string exe)
    {
        if (Regex.IsMatch(exe, @"^[\p{L}\p{M}\p{N}_\-.:\\/~]+$")) return exe + " codex";
        if (exe.IndexOfAny("&<>()@^|%!$`\"".ToCharArray()) >= 0)
            throw new SettingsException($"Codex cannot safely run a program from {exe}: the folder name has a character a shell would misread.");
        return $"{ViaCmd}\"{exe}\" codex";
    }

    private const string ViaCmd = "cmd /d /c ";

    private static bool IsOurs(JsonNode? hook)
    {
        if (hook is not JsonObject o || o["command"] is not JsonValue v || !v.TryGetValue(out string? command)) return false;
        command = command.Trim();
        if (command.StartsWith(ViaCmd, StringComparison.Ordinal)) command = command[ViaCmd.Length..];
        if (command.StartsWith('"'))
        {
            var end = command.IndexOf('"', 1);
            if (end < 0) return false;
            command = command[1..end];
        }
        else if (command.EndsWith(" codex", StringComparison.Ordinal))
        {
            command = command[..^" codex".Length];
        }
        return string.Equals(Path.GetFileName(command), HookFileName, StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>Takes out our hook objects, and groups or events only if that emptied them.</summary>
    private static bool Remove(JsonObject root)
    {
        if (root["hooks"] is not JsonObject hooks) return false;
        var changed = false;
        foreach (var (name, value) in hooks.ToList())
        {
            var groups = (JsonArray)value!;
            foreach (var group in groups.ToList())
            {
                var list = (JsonArray)group!["hooks"]!;
                var ours = list.Where(IsOurs).ToList();
                if (ours.Count == 0) continue;
                foreach (var hook in ours) list.Remove(hook);
                if (list.Count == 0) groups.Remove(group);
                changed = true;
                if (groups.Count == 0) hooks.Remove(name);
            }
        }
        if (changed && hooks.Count == 0) root.Remove("hooks");
        return changed;
    }

    private static (byte[] Bytes, JsonObject Root, string Text) Read(string file)
    {
        try
        {
            var bytes = File.ReadAllBytes(file);
            var bom = bytes.AsSpan().StartsWith(Encoding.UTF8.Preamble) ? 3 : 0;
            var text = new UTF8Encoding(false, true).GetString(bytes, bom, bytes.Length - bom);
            var options = new JsonDocumentOptions { AllowDuplicateProperties = false };
            if (JsonNode.Parse(text, null, options) is not JsonObject root || !HasExpectedShape(root))
                throw new SettingsException($"{file} is not laid out as expected, so it was not changed.");
            return (bytes, root, text);
        }
        catch (Exception e) when (e is JsonException or IOException or UnauthorizedAccessException or DecoderFallbackException)
        {
            throw new SettingsException($"{file} could not be read safely, so it was not changed: {e.Message}", e);
        }
    }

    private static bool HasExpectedShape(JsonObject root) =>
        !root.TryGetPropertyValue("hooks", out var hooks) ||
        (hooks is JsonObject o && o.All(e => e.Value is JsonArray groups &&
            groups.All(g => g is JsonObject group && group["hooks"] is JsonArray list && list.All(h => h is JsonObject))));

    /// <summary>Internal so a test can change the file between the read and the replace.</summary>
    internal static void Edit(string file, Func<JsonObject, bool> change)
    {
        try
        {
            var target = File.Exists(file) ? File.ResolveLinkTarget(file, true)?.FullName ?? file : file;
            var exists = File.Exists(target);
            var (before, root, text) = exists ? Read(target) : ([], new JsonObject(), "");
            if (!change(root)) return;

            var options = new JsonSerializerOptions
            {
                WriteIndented = true,
                Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
                NewLine = text.Contains("\r\n") || !exists ? "\r\n" : "\n",
            };
            var after = new UTF8Encoding(false).GetBytes(Readable(root.ToJsonString(options)) + options.NewLine);

            Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(target))!);
            var temp = target + ".tapalight.tmp";
            File.WriteAllBytes(temp, after);
            if (exists)
            {
                if (!File.ReadAllBytes(target).AsSpan().SequenceEqual(before))
                {
                    File.Delete(temp);
                    throw new SettingsException($"{file} changed while being edited. Try again.");
                }
                Backup(target, before);
            }
            File.Move(temp, target, true);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            throw new SettingsException($"Could not change {file}: {e.Message}", e);
        }
    }

    /// <summary>The serializer escapes emoji and the like even in relaxed mode; put the characters back.</summary>
    private static string Readable(string json) => Regex.Replace(json,
        @"(?<!\\)((?:\\\\)*)\\u(D[89AB][0-9A-F]{2})\\u(D[C-F][0-9A-F]{2})",
        m => m.Groups[1].Value + (char)Convert.ToInt32(m.Groups[2].Value, 16) + (char)Convert.ToInt32(m.Groups[3].Value, 16));

    /// <summary>Names the backups. A test holds it still to make two names collide.</summary>
    internal static Func<DateTime> Clock { get; set; } = () => DateTime.Now;

    private static void Backup(string target, byte[] content)
    {
        var stamp = Clock().ToString("yyyyMMdd-HHmmssfff");
        for (var n = 0; ; n++)
        {
            var path = $"{target}.tapalight-{stamp}{(n == 0 ? "" : "-" + n)}.bak";
            if (File.Exists(path)) continue;
            using var stream = new FileStream(path, FileMode.CreateNew);
            stream.Write(content);
            return;
        }
    }
}
