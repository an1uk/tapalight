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

    [Fact]
    public void Codex_path_with_spaces_is_quoted_and_still_recognised()
    {
        HookSettings.Connect(FilePath, AiApp.Codex, @"C:\Users\A B\tapalight-hook.exe");
        Assert.Equal("\"C:\\Users\\A B\\tapalight-hook.exe\" codex", (string?)Read()["hooks"]!["Stop"]![0]!["hooks"]![0]!["command"]);
        HookSettings.Disconnect(FilePath);
        Assert.False(HookSettings.IsConnected(FilePath));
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
    [InlineData("{ // mine\n}")]
    [InlineData("{\"a\":1,\"a\":2}")]
    [InlineData("{\"hooks\":[]}")]
    [InlineData("{\"hooks\":{\"Stop\":{}}}")]
    [InlineData("[1]")]
    [InlineData("{broken")]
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

    [Fact]
    public void Config_folder_variables_are_honoured()
    {
        string? Env(string name) => name == "CLAUDE_CONFIG_DIR" ? @"D:\cfg" : null;
        Assert.Equal(@"D:\cfg\settings.json", HookSettings.FilePath(AiApp.Claude, Env, @"C:\Users\u"));
        Assert.Equal(@"C:\Users\u\.codex\hooks.json", HookSettings.FilePath(AiApp.Codex, Env, @"C:\Users\u"));
    }
}
