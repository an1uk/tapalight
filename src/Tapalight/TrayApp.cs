using System.Runtime.InteropServices;
using Microsoft.Win32;
using Tapalight.Core;

namespace Tapalight;

internal sealed partial class TrayApp : ApplicationContext
{
    private readonly Engine _engine;
    private readonly Connections _connections;
    private readonly NotifyIcon _tray = new();
    private readonly ToolStripMenuItem _status = new() { Enabled = false };
    private readonly ToolStripMenuItem _pause = new("Pause");
    private readonly ToolStripMenuItem _claude = new();
    private readonly ToolStripMenuItem _codex = new();
    private readonly ToolStripMenuItem _startup = new("Start with Windows");
    private readonly Dictionary<Color, Icon> _icons = [];
    private readonly SynchronizationContext _ui;
    private (Status, bool, string?)? _last;
    private bool _stopped;

    public TrayApp(Engine engine, Connections connections)
    {
        (_engine, _connections) = (engine, connections);
        var menu = new ContextMenuStrip();
        menu.Items.AddRange(new ToolStripItem[] { _status, new ToolStripSeparator(), _pause, _claude, _codex, _startup, new ToolStripSeparator() });
        menu.Items.Add("Quit", null, (_, _) => Quit(tell: true));
        menu.Opening += (_, _) => RefreshMenu();
        _ui = SynchronizationContext.Current ?? new WindowsFormsSynchronizationContext();

        _pause.Click += (_, _) => { _pause.Checked = !_pause.Checked; _engine.SetPaused(_pause.Checked); };
        _claude.Click += (_, _) => Toggle(AiApp.Claude);
        _codex.Click += (_, _) => Toggle(AiApp.Codex);
        _startup.Click += (_, _) => Connections.StartsWithWindows = !_startup.Checked;

        _tray.ContextMenuStrip = menu;
        Show(Status.Idle, false, null);
        _tray.Visible = true;

        engine.Changed += (status, paused, problem) => _ui.Post(_ => Show(status, paused, problem), null);
        SystemEvents.PowerModeChanged += OnPower;
        SystemEvents.SessionEnding += OnSessionEnding;
        engine.Start();

        if (!connections.IsConnected(AiApp.Claude) && !connections.IsConnected(AiApp.Codex))
            _tray.ShowBalloonTip(8000, "Tapalight", "Right-click this icon to connect Claude or Codex.", ToolTipIcon.Info);
    }

    private void RefreshMenu()
    {
        _claude.Text = _connections.IsConnected(AiApp.Claude) ? "Disconnect Claude" : "Connect Claude";
        _codex.Text = _connections.IsConnected(AiApp.Codex) ? "Disconnect Codex" : "Connect Codex";
        _startup.Checked = Connections.StartsWithWindows;
    }

    private void Toggle(AiApp app)
    {
        try
        {
            if (_connections.IsConnected(app))
            {
                _connections.Disconnect(app);
                _engine.Forget(app);
                return;
            }
            _connections.Connect(app);
            var note = app == AiApp.Codex
                ? "Codex will ask you to review and trust the new hooks. Until you do, it reports nothing."
                : "Restart any Claude sessions that are already open.";
            MessageBox.Show($"{app} is connected. A backup of its settings was kept.\n\n{note}", "Tapalight");
        }
        catch (SettingsException e)
        {
            MessageBox.Show(e.Message, "Tapalight", MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    private void Show(Status status, bool paused, string? problem)
    {
        if (_stopped || _last == (status, paused, problem)) return;
        _last = (status, paused, problem);
        var (text, colour) = paused ? ("Paused", Color.Gray) : status switch
        {
            Status.Running => ("Working", Color.DodgerBlue),
            Status.Attention => ("Needs you", Color.Orange),
            Status.Done => ("Finished", Color.LimeGreen),
            Status.Failed => ("Failed", Color.Red),
            _ => ("Idle", Color.Silver),
        };
        _status.Text = problem ?? text;
        var tip = $"Tapalight: {problem ?? text}";
        _tray.Text = tip.Length > 127 ? tip[..127] : tip;
        _tray.Icon = Dot(colour);
    }

    private Icon Dot(Color colour)
    {
        if (_icons.TryGetValue(colour, out var icon)) return icon;
        using var bitmap = new Bitmap(32, 32);
        using (var g = Graphics.FromImage(bitmap))
        using (var brush = new SolidBrush(colour))
        {
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            g.FillEllipse(brush, 3, 3, 26, 26);
        }
        var handle = bitmap.GetHicon();
        using (var temporary = Icon.FromHandle(handle)) _icons[colour] = (Icon)temporary.Clone();
        DestroyIcon(handle);
        return _icons[colour];
    }

    private void OnPower(object sender, PowerModeChangedEventArgs e)
    {
        if (e.Mode == PowerModes.Suspend) _engine.Sleep();
        else if (e.Mode == PowerModes.Resume) _engine.Wake();
    }

    private void OnSessionEnding(object sender, SessionEndingEventArgs e) => _engine.EndingSession();

    /// <summary>For the installer, from the control pipe.</summary>
    public string QuitFromOutside()
    {
        var restored = false;
        var done = new ManualResetEventSlim();
        _ui.Post(_ => { restored = Quit(tell: false); done.Set(); }, null);
        done.Wait(TimeSpan.FromSeconds(10));
        return $"{(restored ? "restored" : "failed")} {Environment.ProcessId}";
    }

    private bool Quit(bool tell)
    {
        SystemEvents.PowerModeChanged -= OnPower;
        SystemEvents.SessionEnding -= OnSessionEnding;
        _stopped = true;
        var restored = _engine.Stop();
        _tray.Visible = false;
        if (!restored && tell)
            MessageBox.Show("The keypad could not be restored. Unplug it and plug it in again.", "Tapalight");
        // Let an outside caller get its answer before the process ends.
        var timer = new System.Windows.Forms.Timer { Interval = 500 };
        timer.Tick += (_, _) => { timer.Stop(); ExitThread(); };
        timer.Start();
        return restored;
    }

    [LibraryImport("user32")] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool DestroyIcon(nint handle);
}
