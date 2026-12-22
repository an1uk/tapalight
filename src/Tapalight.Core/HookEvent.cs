using System.Text.Json;

namespace Tapalight.Core;

/// <summary>One hook message. Only the allow-listed fields exist, and wrong types read as absent.</summary>
public sealed record HookEvent(string App, string Name, string SessionId)
{
    public string? TurnId { get; init; }
    public string? ToolName { get; init; }
    public string? ToolUseId { get; init; }
    public string? AgentId { get; init; }
    public string? Source { get; init; }
    public string? NotificationType { get; init; }
    public IReadOnlyList<string> BackgroundTasks { get; init; } = [];

    /// <summary>Null for anything that is not a usable message. Never throws.</summary>
    public static HookEvent? Parse(ReadOnlySpan<byte> json)
    {
        try
        {
            var reader = new Utf8JsonReader(json);
            using var doc = JsonDocument.ParseValue(ref reader);
            var root = doc.RootElement;
            if (root.ValueKind != JsonValueKind.Object) return null;

            string? Text(string name) =>
                root.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString() : null;

            if (Text("app") is not { Length: > 0 } app || Text("hook_event_name") is not { Length: > 0 } name ||
                Text("session_id") is not { Length: > 0 } session) return null;

            var tasks = root.TryGetProperty("background_tasks", out var list) && list.ValueKind == JsonValueKind.Array
                ? list.EnumerateArray().Where(t => t.ValueKind == JsonValueKind.String).Select(t => t.GetString()!).ToArray()
                : [];

            return new HookEvent(app, name, session)
            {
                TurnId = Text("turn_id") ?? Text("prompt_id"),
                ToolName = Text("tool_name"),
                ToolUseId = Text("tool_use_id"),
                AgentId = Text("agent_id"),
                Source = Text("source"),
                NotificationType = Text("notification_type"),
                BackgroundTasks = tasks,
            };
        }
        catch (Exception e) when (e is JsonException or InvalidOperationException or ArgumentException)
        {
            return null;
        }
    }
}
