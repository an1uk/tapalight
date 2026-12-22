using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json.Nodes;
using Tapalight.Core;

namespace Tapalight.Tests;

public sealed class HookSettingsTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("tapalight").FullName;
    private string FilePath => Path.Combine(_dir, "settings.json");
    private const string Exe = @"C:\Apps\Tapalight\tapalight-hook.exe";
    private const string Own = """
        {
          "theme": "dark ✓ café",
          "hooks": {
            "PreToolUse": [ { "matcher": "Bash", "hooks": [ { "type": "command", "command": "rtk hook" } ] } ],
            "Stop": [ { "hooks": [ { "type": "command", "command": "C:\\mine\\not-tapalight-hook.exe" } ] } ]
          }
        }
        """;
    public void Dispose() => Directory.Delete(_dir, true);

    private JsonNode Read() => JsonNode.Parse(File.ReadAllText(FilePath))!;
    private static bool Same(string a, string b) => JsonNode.DeepEquals(JsonNode.Parse(a), JsonNode.Parse(b));

    [Fact]
    public void Connect_creates_a_missing_file_and_its_folder()
    {
        var file = Path.Combine(_dir, "new", "hooks.json");
        HookSettings.Connect(file, AiApp.Codex, Exe);
        Assert.True(HookSettings.IsConnected(file));
        var hook = JsonNode.Parse(File.ReadAllText(file))!["hooks"]!["Stop"]![0]!["hooks"]![0]!;
        Assert.Equal(Exe + " codex", (string?)hook["command"]);
        Assert.Equal(Exe + " codex", (string?)hook["commandWindows"]);
        Assert.Equal(5, (int)hook["timeout"]!);
    }

    [Fact]
    public void Claude_uses_the_exec_form_and_every_listed_event()
    {
        HookSettings.Connect(FilePath, AiApp.Claude, @"C:\Program Files\T\tapalight-hook.exe");
        var hooks = Read()["hooks"]!.AsObject();
        Assert.Equal(16, hooks.Count);
        var hook = hooks["PermissionRequest"]![0]!["hooks"]![0]!;
        Assert.Equal(@"C:\Program Files\T\tapalight-hook.exe", (string?)hook["command"]);
        Assert.Equal("claude", (string?)hook["args"]![0]);
    }

    [Theory]
    [InlineData("plain")]
    [InlineData("José")]
    [InlineData("John Smith")]
    [InlineData("O'Brien")]
    [InlineData("Mary O'Neil")]
    public void The_codex_command_runs_under_both_shells_and_is_recognised(string folder)
    {
        var dir = Directory.CreateDirectory(Path.Combine(_dir, folder)).FullName;
        var exe = Path.Combine(dir, "tapalight-hook.exe");
        File.Copy(Path.Combine(AppContext.BaseDirectory, "tapalight-hook.exe"), exe);
        HookSettings.Connect(FilePath, AiApp.Codex, exe);
        var line = (string)Read()["hooks"]!["Stop"]![0]!["hooks"]![0]!["commandWindows"]!;

        foreach (var (shell, arguments) in new[]
        {
            ("cmd.exe", $"/c \"{line}\""),
            ("powershell.exe", "-NoProfile -EncodedCommand " + Convert.ToBase64String(Encoding.Unicode.GetBytes(line + "; exit $LASTEXITCODE"))),
        })
        {
            using var socket = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
            var start = new ProcessStartInfo(shell, arguments) { RedirectStandardInput = true, RedirectStandardError = true, UseShellExecute = false };
            start.Environment["TAPALIGHT_PORT"] = ((IPEndPoint)socket.Client.LocalEndPoint!).Port.ToString();
            using var process = Process.Start(start)!;
            process.StandardInput.Write("{\"hook_event_name\":\"Stop\",\"session_id\":\"s\"}");
            process.StandardInput.Close();
            Assert.True(process.WaitForExit(60000));
            Assert.True(socket.Client.Poll(3_000_000, SelectMode.SelectRead), $"{shell} did not run: {line}");
        }

        HookSettings.Disconnect(FilePath);
        Assert.False(HookSettings.IsConnected(FilePath));
    }

    [Fact]
    public void A_codex_path_no_shell_can_be_trusted_with_is_refused() =>
        Assert.Throws<SettingsException>(() => HookSettings.Connect(FilePath, AiApp.Codex, @"C:\A & B\tapalight-hook.exe"));

    [Theory]
    [InlineData("")]
    [InlineData("{ // nothing of ours\n}")]
    public void Disconnect_ignores_a_file_that_cannot_hold_our_hooks(string text)
    {
        File.WriteAllText(FilePath, text);
        HookSettings.Disconnect(FilePath);
        Assert.Equal(text, File.ReadAllText(FilePath));
    }

    [Fact]
    public void Emoji_stay_as_written()
    {
        File.WriteAllText(FilePath, "{\"note\":\"go 🚀\",\"literal\":\"\\\\uD83D\\\\uDE80\"}");
        HookSettings.Connect(FilePath, AiApp.Claude, Exe);
        var text = File.ReadAllText(FilePath);
        Assert.Contains("go 🚀", text);
        Assert.Contains("\\\\uD83D\\\\uDE80", text);
    }

    [Fact]
    public void Connect_keeps_the_users_hooks_and_disconnect_restores_the_content()
    {
        File.WriteAllText(FilePath, Own);
        HookSettings.Connect(FilePath, AiApp.Claude, Exe);
        Assert.Equal("rtk hook", (string?)Read()["hooks"]!["PreToolUse"]![0]!["hooks"]![0]!["command"]);
        Assert.Contains("dark ✓ café", File.ReadAllText(FilePath));
        HookSettings.Disconnect(FilePath);
        Assert.True(Same(Own, File.ReadAllText(FilePath)));
    }

    [Fact]
    public void Connecting_twice_does_not_duplicate()
    {
        HookSettings.Connect(FilePath, AiApp.Claude, Exe);
        HookSettings.Connect(FilePath, AiApp.Claude, Exe);
        Assert.Single(Read()["hooks"]!["Stop"]!.AsArray());
    }

    [Fact]
    public void Our_hook_in_a_shared_group_is_removed_alone()
    {
        File.WriteAllText(FilePath, """{"hooks":{"Stop":[{"hooks":[{"type":"command","command":"mine"},{"type":"command","command":"C:\\x\\tapalight-hook.exe","args":["claude"]}]}]}}""");
        HookSettings.Disconnect(FilePath);
        Assert.True(Same("""{"hooks":{"Stop":[{"hooks":[{"type":"command","command":"mine"}]}]}}""", File.ReadAllText(FilePath)));
    }

    [Theory]
    [InlineData("{ // tapalight-hook\n}")]
    [InlineData("{\"a\":\"tapalight-hook\",\"a\":2}")]
    [InlineData("{\"x\":\"tapalight-hook\",\"hooks\":[]}")]
    [InlineData("{\"x\":\"tapalight-hook\",\"hooks\":{\"Stop\":{}}}")]
    [InlineData("[\"tapalight-hook\"]")]
    [InlineData("{broken tapalight-hook")]
    public void Anything_unexpected_is_refused_and_left_alone(string text)
    {
        File.WriteAllText(FilePath, text);
        Assert.Throws<SettingsException>(() => HookSettings.Connect(FilePath, AiApp.Claude, Exe));
        Assert.Throws<SettingsException>(() => HookSettings.Disconnect(FilePath));
        Assert.Equal(text, File.ReadAllText(FilePath));
    }

    [Fact]
    public void Bom_is_accepted_and_line_endings_are_kept()
    {
        File.WriteAllText(FilePath, "{\r\n  \"theme\": \"x\"\r\n}\r\n", new UTF8Encoding(true));
        HookSettings.Connect(FilePath, AiApp.Claude, Exe);
        var bytes = File.ReadAllBytes(FilePath);
        Assert.NotEqual(0xEF, bytes[0]);
        Assert.DoesNotContain("\n", File.ReadAllText(FilePath).Replace("\r\n", ""));
    }

    [Fact]
    public void Every_change_keeps_its_own_backup()
    {
        File.WriteAllText(FilePath, Own);
        HookSettings.Connect(FilePath, AiApp.Claude, Exe);
        HookSettings.Disconnect(FilePath);
        var backups = Directory.GetFiles(_dir, "settings.json.tapalight-*.bak");
        Assert.Equal(2, backups.Length);
        Assert.Contains(backups, b => File.ReadAllText(b) == Own);
    }

    [Fact]
    public void Disconnect_without_our_entries_rewrites_nothing()
    {
        File.WriteAllText(FilePath, Own);
        HookSettings.Disconnect(FilePath);
        Assert.Equal(Own, File.ReadAllText(FilePath));
        Assert.Single(Directory.GetFiles(_dir));
    }

    /// <summary>Skipped, with the reason shown, where Windows will not let this account make a file link.</summary>
    private sealed class LinkFactAttribute : FactAttribute
    {
        public LinkFactAttribute()
        {
            var dir = Directory.CreateTempSubdirectory("tapalight").FullName;
            try
            {
                File.CreateSymbolicLink(Path.Combine(dir, "link"), Path.Combine(dir, "target"));
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                Skip = "Windows refused to create a symbolic link (it needs Developer Mode or administrator rights): " + e.Message;
            }
            finally
            {
                Directory.Delete(dir, true);
            }
        }
    }

    [LinkFact]
    public void A_linked_settings_file_is_edited_at_its_target()
    {
        var real = Directory.CreateDirectory(Path.Combine(_dir, "real")).FullName;
        var target = Path.Combine(real, "settings.json");
        File.WriteAllText(target, Own);
        File.CreateSymbolicLink(FilePath, target);

        HookSettings.Connect(FilePath, AiApp.Claude, Exe);

        Assert.Equal(target, new FileInfo(FilePath).LinkTarget);
        Assert.Contains("tapalight-hook.exe\"", File.ReadAllText(target));
        Assert.True(HookSettings.IsConnected(FilePath));
        Assert.Single(Directory.GetFiles(real, "settings.json.tapalight-*.bak"));
        Assert.Empty(Directory.GetFiles(_dir, "*.bak"));
    }

    [Fact]
    public void A_change_between_read_and_replace_aborts()
    {
        File.WriteAllText(FilePath, Own);
        var error = Assert.Throws<SettingsException>(() => HookSettings.Edit(FilePath, root =>
        {
            File.WriteAllText(FilePath, "{\"someone\":\"else\"}");  // another program saves while we hold the old content
            root["ours"] = true;
            return true;
        }));
        Assert.Contains("changed while being edited", error.Message);
        Assert.Equal("{\"someone\":\"else\"}", File.ReadAllText(FilePath));
        Assert.Single(Directory.GetFiles(_dir));  // neither a temporary file nor a backup is left
    }

    [Fact]
    public void A_backup_never_overwrites_another()
    {
        var clock = HookSettings.Clock;
        HookSettings.Clock = () => new DateTime(2026, 1, 2, 3, 4, 5, 6);
        try
        {
            var first = FilePath + ".tapalight-20260102-030405006.bak";
            File.WriteAllText(first, "earlier");
            File.WriteAllText(FilePath, Own);
            HookSettings.Connect(FilePath, AiApp.Claude, Exe);
            var connected = File.ReadAllText(FilePath);
            HookSettings.Disconnect(FilePath);

            Assert.Equal("earlier", File.ReadAllText(first));
            Assert.Equal(Own, File.ReadAllText(FilePath + ".tapalight-20260102-030405006-1.bak"));
            Assert.Equal(connected, File.ReadAllText(FilePath + ".tapalight-20260102-030405006-2.bak"));
            Assert.Equal(3, Directory.GetFiles(_dir, "*.bak").Length);
        }
        finally
        {
            HookSettings.Clock = clock;
        }
    }

    [Fact]
    public void A_utf16_file_with_our_entry_is_refused()
    {
        File.WriteAllText(FilePath, """{"hooks":{"Stop":[{"hooks":[{"type":"command","command":"C:\\x\\tapalight-hook.exe"}]}]}}""", Encoding.Unicode);
        var before = File.ReadAllBytes(FilePath);
        foreach (var change in new Action[] { () => HookSettings.Disconnect(FilePath), () => HookSettings.Connect(FilePath, AiApp.Claude, Exe) })
            Assert.Contains(FilePath, Assert.Throws<SettingsException>(change).Message);
        Assert.False(HookSettings.IsConnected(FilePath));
        Assert.Equal(before, File.ReadAllBytes(FilePath));
        Assert.Single(Directory.GetFiles(_dir));
    }

    // The exact commands 0.1.0 writes, which the native version must reproduce byte for byte.
    [Theory]
    [InlineData("plain", "C:\\Apps\\plain\\tapalight-hook.exe codex")]
    [InlineData("Jos\u00E9", "C:\\Apps\\Jos\u00E9\\tapalight-hook.exe codex")]
    [InlineData("Jose\u0301", "C:\\Apps\\Jose\u0301\\tapalight-hook.exe codex")]
    [InlineData("\u4E2D\u6587", "C:\\Apps\\\u4E2D\u6587\\tapalight-hook.exe codex")]
    [InlineData("\U0001F600", "cmd /d /c \"C:\\Apps\\\U0001F600\\tapalight-hook.exe\" codex")]
    [InlineData("John Smith", "cmd /d /c \"C:\\Apps\\John Smith\\tapalight-hook.exe\" codex")]
    [InlineData("O'Brien", "cmd /d /c \"C:\\Apps\\O'Brien\\tapalight-hook.exe\" codex")]
    public void Golden_codex_commands(string folder, string command)
    {
        HookSettings.Connect(FilePath, AiApp.Codex, $@"C:\Apps\{folder}\tapalight-hook.exe");
        var hook = Read()["hooks"]!["Stop"]![0]!["hooks"]![0]!;
        Assert.Equal(command, (string?)hook["command"]);
        Assert.Equal(command, (string?)hook["commandWindows"]);
    }

    [Fact]
    public void Config_folder_variables_are_honoured()
    {
        string? Env(string name) => name == "CLAUDE_CONFIG_DIR" ? @"D:\cfg" : null;
        Assert.Equal(@"D:\cfg\settings.json", HookSettings.FilePath(AiApp.Claude, Env, @"C:\Users\u"));
        Assert.Equal(@"C:\Users\u\.codex\hooks.json", HookSettings.FilePath(AiApp.Codex, Env, @"C:\Users\u"));
    }
}
