using System.Diagnostics;
using System.Net.Sockets;
using Tapalight.Core;

namespace Tapalight;

internal static class Program
{
    private const int DefaultPort = 47652;

    /// <summary>
    /// Options: --quit and --disconnect-all (used by the installer), --probe (read-only keypad check), and for testing
    /// --simulate (no keypad) and --port N.
    /// </summary>
    [STAThread]
    private static int Main(string[] args)
    {
        var simulate = args.Contains("--simulate");
        var at = Array.IndexOf(args, "--port");
        var port = at >= 0 && at + 1 < args.Length && int.TryParse(args[at + 1], out var p) ? p : DefaultPort;
        var data = Environment.GetEnvironmentVariable("TAPALIGHT_DATA") is { Length: > 0 } folder
            ? folder
            : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Tapalight");
        // A pretend keypad must never touch the record of what is on the real one.
        if (simulate && Environment.GetEnvironmentVariable("TAPALIGHT_DATA") is not { Length: > 0 })
            data = Path.Combine(data, "simulate");

        var simulated = new SimulatedPort();
        Func<ILedPort> connect = simulate ? () => simulated : HidPort.Open;

        if (args.Contains("--probe")) return Probe(data);
        if (args.Contains("--quit")) return Quit(data, connect);
        if (args.Contains("--disconnect-all")) return DisconnectAll(data);

        using var single = new Mutex(true, "Local\\Tapalight", out var first);
        if (!first) return 0;

        ApplicationConfiguration.Initialize();
        Engine engine;
        try
        {
            engine = new Engine(port, data, connect);
        }
        catch (SocketException)
        {
            MessageBox.Show($"Tapalight cannot listen on port {port}; another program or Windows user has it.", "Tapalight");
            return 1;
        }
        using (engine)
        {
            var app = new TrayApp(engine, new Connections(data));
            Control.Serve(command => command == "quit" ? app.QuitFromOutside() : "unknown");
            Application.Run(app);
        }
        return 0;
    }

    /// <summary>0 once nothing is running and the lighting is the user's own; 2 if it could not be restored.</summary>
    private static int Quit(string data, Func<ILedPort> connect)
    {
        if (Control.Send("quit") is { } answer)
        {
            var parts = answer.Split(' ');
            if (parts.Length == 2 && int.TryParse(parts[1], out var id))
            {
                try { using var process = Process.GetProcessById(id); process.WaitForExit(10000); }
                catch (ArgumentException) { } // already gone
            }
            return parts[0] == "restored" ? 0 : 2;
        }
        var lights = new KeypadLights(new LightingStore(Path.Combine(data, "lighting.json")));
        return new Controller(new StatusBoard(), lights, connect).Restore() ? 0 : 2;
    }

    /// <summary>Read-only hardware check: writes what it found to probe.txt. Sends no lighting writes.</summary>
    private static int Probe(string data)
    {
        var lines = new List<string>();
        var ok = false;
        try
        {
            using var port = HidPort.Open();
            for (var i = 0; i < Packets.LedCount; i++) lines.Add($"LED {i}: {Convert.ToHexString(port.Read(i))}");
            ok = true;
        }
        catch (Exception e) when (e is IOException or InvalidOperationException)
        {
            lines.Add(e.Message);
        }
        Directory.CreateDirectory(data);
        File.WriteAllLines(Path.Combine(data, "probe.txt"), lines);
        return ok ? 0 : 1;
    }

    /// <summary>1 if a settings file could not be changed; the reason is left in last-error.txt.</summary>
    private static int DisconnectAll(string data)
    {
        var connections = new Connections(data);
        var errors = new List<string>();
        foreach (var app in Enum.GetValues<AiApp>())
        {
            try { connections.Disconnect(app); }
            catch (SettingsException e) { errors.Add(e.Message); }
        }
        if (errors.Count == 0) return 0;
        Directory.CreateDirectory(data);
        File.WriteAllLines(Path.Combine(data, "last-error.txt"), errors);
        return 1;
    }
}
