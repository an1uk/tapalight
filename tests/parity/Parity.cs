// The C# 0.1.0 side of the parity check: Parity <inputs> <work> <output>. See run.ps1, which builds it
// with the sources of tag v0.1.0. parity.cpp is the same program over the native code, line for line.
using System.Globalization;
using System.Text;
using System.Text.Json;
using Tapalight;
using Tapalight.Core;

var (inputs, work, output) = (args[0], args[1], args[2]);
var lines = new List<string>();
var crashes = new SortedDictionary<string, int>();
var crashed = new SortedSet<string>(StringComparer.Ordinal);
var current = "";

static string B64(byte[] bytes) => "b64:" + Convert.ToBase64String(bytes);
static string Text64(string text) => B64(Encoding.UTF8.GetBytes(text));
static string File64(string file) => File.Exists(file) ? B64(File.ReadAllBytes(file)) : "-";

// A crash of 0.1.0 counts as a refusal, and is reported.
string Try(Action action)
{
    try { action(); return "ok"; }
    catch (SettingsException) { return "refused"; }
    catch (Exception e)
    {
        crashes[e.GetType().Name] = crashes.GetValueOrDefault(e.GetType().Name) + 1;
        crashed.Add(current);
        return "refused";
    }
}

// Status messages.
{
    var board = new StatusBoard();
    var number = 0;
    foreach (var line in File.ReadLines(Path.Combine(inputs, "events.txt")))
    {
        number++;
        var part = line.Split(' ');
        if (part[0] == "S")
        {
            board = new StatusBoard();
            lines.Add("S");
            continue;
        }
        if (part[0] == "F")
        {
            board.Forget(part[1]);
            continue;
        }
        var now = double.Parse(part[1], CultureInfo.InvariantCulture);
        var (parsed, own) = ("-", "-");
        if (part[0] == "E")
        {
            var e = HookEvent.Parse(part[2] == "-" ? [] : Convert.FromHexString(part[2]));
            parsed = e == null ? "0" : "1";
            if (e != null)
            {
                board.Handle(e, now);
                own = board.SessionStatus(e.App, e.SessionId, now).ToString();
            }
        }
        lines.Add($"{number} {parsed} {own} {board.Display(now)}");
    }
}

// Where the settings are.
{
    var number = 0;
    foreach (var line in File.ReadAllText(Path.Combine(inputs, "paths.txt")).Split('\n', StringSplitOptions.RemoveEmptyEntries))
    {
        var value = line == "unset" ? null : line[1..];
        foreach (var app in new[] { AiApp.Claude, AiApp.Codex })
        {
            var variable = app == AiApp.Claude ? "CLAUDE_CONFIG_DIR" : "CODEX_HOME";
            var path = HookSettings.FilePath(app, name => name == variable ? value : null, @"H:\home");
            lines.Add($"path {number} {app} {Text64(path)}");
        }
        number++;
    }
}

// Settings files.
var folder = Path.Combine(work, "s");
var target = Path.Combine(folder, "settings.json");

void Reset(string source)
{
    if (Directory.Exists(folder)) Directory.Delete(folder, true);
    Directory.CreateDirectory(folder);
    if (File.Exists(source)) File.Copy(source, target);
}

// The file, and whatever else is in its folder: backups under one name each, anything else under its own.
string Files()
{
    var others = Directory.GetFiles(folder).Where(f => f != target)
        .Select(f => (Path.GetFileName(f).StartsWith("settings.json.tapalight-") && f.EndsWith(".bak") ? "bak" : Path.GetFileName(f)) + " " + File64(f))
        .Order(StringComparer.Ordinal);
    return string.Join(' ', new[] { File64(target) }.Concat(others));
}

string State() => HookSettings.IsConnected(target) ? "yes" : "no";

foreach (var line in File.ReadAllText(Path.Combine(inputs, "settings.txt")).Split('\n', StringSplitOptions.RemoveEmptyEntries))
{
    var (name, hook) = (line.Split('\t')[0], line.Split('\t')[1]);
    var source = Path.Combine(inputs, "settings", name + ".json");
    current = name;

    Reset(source);
    var state = "no";
    Try(() => state = State());
    lines.Add($"{name} original state {state}");
    lines.Add($"{name} original disconnect {Try(() => HookSettings.Disconnect(target))} {Files()}");

    foreach (var app in new[] { AiApp.Claude, AiApp.Codex })
    {
        Reset(source);
        lines.Add($"{name} {app} connect {Try(() => HookSettings.Connect(target, app, hook))} {Files()}");
        state = "no";
        Try(() => state = State());
        lines.Add($"{name} {app} state {state}");
        lines.Add($"{name} {app} disconnect {Try(() => HookSettings.Disconnect(target))} {Files()}");
    }
}

// Connections: what was connected is remembered, and the variable may have moved since. connections.json
// and the connected files are kept for the native side to take over, as an upgrade does.
{
    var hook = Path.Combine(AppContext.BaseDirectory, HookSettings.HookFileName);
    File.WriteAllText(hook, "not a program");
    File.WriteAllText(Path.Combine(inputs, "hook.txt"), hook, new UTF8Encoding(false));
    for (var scenario = 0; scenario < 8; scenario++)
    {
        var app = (scenario & 1) == 0 ? AiApp.Claude : AiApp.Codex;
        var (moved, again) = ((scenario & 2) != 0, (scenario & 4) != 0);
        var root = Path.Combine(work, "c" + scenario);
        var (first, second) = (Path.Combine(root, "first é 漢 😀 & more"), Path.Combine(root, "second"));
        var data = Path.Combine(root, "data");
        var file = app == AiApp.Claude ? "settings.json" : "hooks.json";

        // Both are set before Connections is touched: it must never fall back to the real profile.
        void Point(string folder)
        {
            Environment.SetEnvironmentVariable("CLAUDE_CONFIG_DIR", folder);
            Environment.SetEnvironmentVariable("CODEX_HOME", folder);
        }

        Directory.CreateDirectory(first);
        Directory.CreateDirectory(second);
        Directory.CreateDirectory(data);
        File.WriteAllText(Path.Combine(first, file), "{\n  \"model\": \"x\"\n}\n", new UTF8Encoding(false));
        Point(first);
        var connections = new Connections(data);

        void Say(string step, string result) => lines.Add(
            $"connections {scenario} {step} {result} connected={connections.IsConnected(app)} " +
            $"{File64(Path.Combine(first, file))} {File64(Path.Combine(second, file))}");

        Say("connect", Try(() => connections.Connect(app)));
        var saved = Path.Combine(inputs, "upgrade", scenario.ToString());
        Directory.CreateDirectory(saved);
        File.Copy(Path.Combine(data, "connections.json"), Path.Combine(saved, "connections.json"));
        File.Copy(Path.Combine(first, file), Path.Combine(saved, "connected.json"));

        if (moved) Point(second);
        Say("moved", "ok");
        if (again) Say("again", Try(() => connections.Connect(app)));
        var stored = JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(Path.Combine(data, "connections.json")))!;
        lines.Add($"connections {scenario} stored {string.Join(' ', stored.OrderBy(p => p.Key, StringComparer.Ordinal).Select(p => p.Key + " " + Text64(p.Value)))}");
        Say("disconnect", Try(() => connections.Disconnect(app)));
    }
}

File.WriteAllText(output, string.Join('\n', lines) + "\n", new UTF8Encoding(false));
Console.WriteLine($"0.1.0 crashes counted as refusals: {(crashes.Count == 0 ? "none" : string.Join(", ", crashes.Select(c => c.Key + " x" + c.Value)))}" +
    (crashed.Count == 0 ? "" : $" in settings cases {string.Join(' ', crashed)}"));
