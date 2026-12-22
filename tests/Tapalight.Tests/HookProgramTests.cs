using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;

namespace Tapalight.Tests;

public class HookProgramTests
{
    private static string Exe() => Path.Combine(AppContext.BaseDirectory, "tapalight-hook.exe");

    private static (string? Sent, string Output, int Exit) Run(string stdin, string app = "claude")
    {
        using var socket = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
        var start = new ProcessStartInfo(Exe(), app)
        {
            RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false,
        };
        start.Environment["TAPALIGHT_PORT"] = ((IPEndPoint)socket.Client.LocalEndPoint!).Port.ToString();
        using var p = Process.Start(start)!;
        var bytes = Encoding.UTF8.GetBytes(stdin);
        p.StandardInput.BaseStream.Write(bytes);
        p.StandardInput.Close();
        var output = p.StandardOutput.ReadToEnd() + p.StandardError.ReadToEnd();
        Assert.True(p.WaitForExit(20000));
        string? sent = null;
        if (socket.Available > 0 || socket.Client.Poll(200_000, SelectMode.SelectRead))
        {
            var from = new IPEndPoint(IPAddress.Any, 0);
            sent = Encoding.UTF8.GetString(socket.Receive(ref from));
        }
        return (sent, output, p.ExitCode);
    }

    [Fact]
    public void Sends_only_allowed_fields_with_the_last_eight_of_each_id()
    {
        var (sent, output, exit) = Run("""
            {"hook_event_name":"PreToolUse","session_id":"0123456789abcdef","tool_use_id":"toolu_AAAABBBBCCCC","tool_name":"Bash",
             "cwd":"C:\\SECRET","prompt":"SECRET","tool_input":{"command":"SECRET","session_id":"SECRET"},
             "background_tasks":[{"type":"subagent","command":"SECRET"}],"source":"has spaces SECRET"}
            """);
        Assert.Equal((0, ""), (exit, output));
        Assert.DoesNotContain("SECRET", sent);
        using var doc = JsonDocument.Parse(sent!);
        var root = doc.RootElement;
        Assert.Equal("claude", root.GetProperty("app").GetString());
        Assert.Equal("89abcdef", root.GetProperty("session_id").GetString());
        Assert.Equal("BBBBCCCC", root.GetProperty("tool_use_id").GetString());
        Assert.Equal("Bash", root.GetProperty("tool_name").GetString());
        Assert.Equal("subagent", root.GetProperty("background_tasks")[0].GetString());
        Assert.False(root.TryGetProperty("source", out _));
    }

    [Fact]
    public void Forwards_a_very_large_payload()
    {
        var (sent, _, exit) = Run("{\"tool_response\":\"" + new string('x', 5_000_000) + "\",\"hook_event_name\":\"PostToolUse\",\"session_id\":\"s\"}", "codex");
        Assert.Equal(0, exit);
        Assert.Contains("\"PostToolUse\"", sent);
        Assert.Contains("\"codex\"", sent);
    }

    [Fact]
    public void Lookalike_text_inside_strings_and_nested_objects_is_not_read()
    {
        var (sent, _, _) = Run("""
            {"note":"\"session_id\":\"fake\" } ]","tool_input":{"hook_event_name":"Fake","a":[1,{"b":"}"}]},
             "n":-1.5e3,"t":true,"z":null,"hook_event_name":"Stop","session_id":"real"}
            """);
        using var doc = JsonDocument.Parse(sent!);
        Assert.Equal("Stop", doc.RootElement.GetProperty("hook_event_name").GetString());
        Assert.Equal("real", doc.RootElement.GetProperty("session_id").GetString());
    }

    [Theory]
    [InlineData("{\"hook_event_name\":\"Stop\",\"session_id\":\"s\"")]
    [InlineData("{\"hook_event_name\":\"Stop\"} trailing")]
    [InlineData("")]
    [InlineData("not json")]
    [InlineData("[1,2]")]
    public void Garbage_exits_zero_and_says_nothing(string stdin)
    {
        var (sent, output, exit) = Run(stdin);
        Assert.Equal((null, "", 0), (sent, output, exit));
    }
}
