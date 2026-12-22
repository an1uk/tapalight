// Claude Code and Codex run this for each hook event. It forwards a few allow-listed fields to
// Tapalight over loopback. It prints nothing and always exits 0, so it can never block a task.
using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

internal static class Program
{
    private static readonly Regex Safe = new(@"^[A-Za-z0-9_.:\-]{1,80}\z");
    private static readonly string[] Names = { "hook_event_name", "tool_name", "notification_type", "source", "reason" };
    private static readonly string[] Ids = { "session_id", "turn_id", "prompt_id", "tool_use_id", "agent_id" };

    private static int Main(string[] args)
    {
        try
        {
            var app = args.Length > 0 && args[0] == "codex" ? "codex" : "claude";
            using var input = new StreamReader(Console.OpenStandardInput(), new UTF8Encoding(false), true);
            var json = new JavaScriptSerializer { MaxJsonLength = int.MaxValue, RecursionLimit = 500 };
            if (json.DeserializeObject(input.ReadToEnd()) is not Dictionary<string, object> payload) return 0;

            var message = new Dictionary<string, object> { ["app"] = app };
            foreach (var name in Names)
                if (Text(payload, name) is { } value) message[name] = value;
            foreach (var name in Ids)
                if (Text(payload, name) is { } value) message[name] = value.Length > 8 ? value.Substring(value.Length - 8) : value;
            if (payload.TryGetValue("background_tasks", out var tasks) && tasks is IEnumerable list and not string)
            {
                var types = new List<string>();
                foreach (var task in list)
                    if (task is Dictionary<string, object> t) types.Add(Text(t, "type") ?? "unknown");
                message["background_tasks"] = types;
            }

            var port = int.TryParse(Environment.GetEnvironmentVariable("TAPALIGHT_PORT"), out var p) ? p : 47652;
            var bytes = Encoding.UTF8.GetBytes(json.Serialize(message));
            using var udp = new UdpClient();
            udp.Send(bytes, bytes.Length, new IPEndPoint(IPAddress.Loopback, port));
        }
        catch (Exception)
        {
            // Reporting a status must never affect the task being watched.
        }
        return 0;
    }

    private static string? Text(Dictionary<string, object> from, string name) =>
        from.TryGetValue(name, out var value) && value is string s && Safe.IsMatch(s) ? s : null;
}
