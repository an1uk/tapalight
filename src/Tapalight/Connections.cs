using System.Text.Json;
using Microsoft.Win32;
using Tapalight.Core;

namespace Tapalight;

/// <summary>Connecting the hooks, remembering which files were edited, and starting with Windows.</summary>
internal sealed class Connections(string dataFolder)
{
    private const string RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";

    private string ConfigPath => Path.Combine(dataFolder, "connections.json");
    private static string HookExe => Path.Combine(AppContext.BaseDirectory, HookSettings.HookFileName);

    private static string DefaultFile(AiApp app) =>
        HookSettings.FilePath(app, Environment.GetEnvironmentVariable, Environment.GetFolderPath(Environment.SpecialFolder.UserProfile));

    private Dictionary<string, string> Load()
    {
        try { return JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(ConfigPath)) ?? []; }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { return []; }
    }

    private IEnumerable<string> Files(AiApp app) =>
        Load().TryGetValue(app.ToString(), out var stored) ? new[] { stored, DefaultFile(app) }.Distinct() : [DefaultFile(app)];

    public bool IsConnected(AiApp app) => Files(app).Any(HookSettings.IsConnected);

    public void Connect(AiApp app)
    {
        if (!File.Exists(HookExe)) throw new SettingsException($"{HookExe} is missing. Reinstall Tapalight.");
        var file = DefaultFile(app);
        HookSettings.Connect(file, app, HookExe);
        var config = Load();
        config[app.ToString()] = file;
        Directory.CreateDirectory(dataFolder);
        File.WriteAllText(ConfigPath, JsonSerializer.Serialize(config));
    }

    public void Disconnect(AiApp app)
    {
        foreach (var file in Files(app)) HookSettings.Disconnect(file);
    }

    public static bool StartsWithWindows
    {
        get
        {
            using var key = Registry.CurrentUser.OpenSubKey(RunKey);
            return key?.GetValue("Tapalight") != null;
        }
        set
        {
            using var key = Registry.CurrentUser.CreateSubKey(RunKey);
            if (value) key.SetValue("Tapalight", $"\"{Environment.ProcessPath}\"");
            else key.DeleteValue("Tapalight", false);
        }
    }
}
