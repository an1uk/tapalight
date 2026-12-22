using Tapalight.Core;

namespace Tapalight.Tests;

public sealed class ControllerTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("tapalight").FullName;
    private readonly StatusBoard _board = new();
    private readonly SimulatedPort _keypad = new();
    private int _connects;
    private bool _unplugged;
    private Controller _c;

    public ControllerTests() => _c = New();
    public void Dispose() => Directory.Delete(_dir, true);

    private Controller New() => new(_board, new KeypadLights(new LightingStore(Path.Combine(_dir, "l.json"))), () =>
    {
        _connects++;
        return _unplugged ? throw new IOException("no keypad") : _keypad;
    });

    private void Event(string name, double now) =>
        _board.Handle(new HookEvent("claude", name, "s") { TurnId = "t" }, now);

    private bool Blue => _keypad.Records[0][0x16] == 255;

    [Fact]
    public void Status_changes_are_painted_and_idle_restores()
    {
        _c.Tick(1);
        Assert.Equal(0, _connects);
        Event("UserPromptSubmit", 2);
        _c.Tick(2);
        Assert.True(Blue);
        Event("Interrupt", 3);
        _c.Tick(3);
        Assert.False(Blue);
    }

    [Fact]
    public void Pause_restores_and_resume_repaints()
    {
        Event("UserPromptSubmit", 1);
        _c.Tick(1);
        _c.Paused = true;
        _c.Tick(2);
        Assert.False(Blue);
        _c.Paused = false;
        _c.Tick(3);
        Assert.True(Blue);
    }

    [Fact]
    public void A_missing_keypad_is_retried_only_every_recheck_and_repainted()
    {
        _unplugged = true;
        Event("UserPromptSubmit", 1);
        for (var t = 1; t < 9; t++) _c.Tick(t);
        Assert.Equal(1, _connects);
        Assert.NotNull(_c.Problem);
        _unplugged = false;
        _c.Tick(1 + Controller.Recheck);
        Assert.True(Blue);
        Assert.Null(_c.Problem);
    }

    [Fact]
    public void A_stale_connection_is_replaced_at_once()
    {
        Event("UserPromptSubmit", 1);
        _c.Tick(1);
        _keypad.FailOnce = true;
        Event("Stop", 2);
        _c.Tick(2);
        Assert.Equal(2, _connects);
        Assert.Equal(255, _keypad.Records[0][0x15]);
    }

    [Fact]
    public void A_restart_after_a_crash_restores_first()
    {
        Event("UserPromptSubmit", 1);
        _c.Tick(1);
        var next = new Controller(new StatusBoard(), new KeypadLights(new LightingStore(Path.Combine(_dir, "l.json"))), () => _keypad);
        next.Tick(50);
        Assert.False(Blue);
    }

    [Fact]
    public void Restore_reports_failure_and_stays_owed()
    {
        Event("UserPromptSubmit", 1);
        _c.Tick(1);
        _unplugged = true;
        _keypad.FailOnce = true;
        Assert.False(_c.Restore());
        _unplugged = false;
        Assert.True(_c.Restore());
        Assert.False(Blue);
    }
}
