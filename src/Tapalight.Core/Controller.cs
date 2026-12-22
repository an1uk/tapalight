namespace Tapalight.Core;

/// <summary>
/// Keeps the keypad showing the board's status, reconnecting as needed. Not thread safe:
/// one thread owns it, the board and the keypad.
/// </summary>
public sealed class Controller(StatusBoard board, KeypadLights lights, Func<ILedPort> connect)
{
    public const double Recheck = 10;

    private ILedPort? _port;
    private Status? _requested;
    private double _checked;

    public bool Paused { get; set; }
    public Status Shown => _requested ?? Status.Idle;
    public string? Problem { get; private set; }

    public void Tick(double now)
    {
        var wanted = Paused ? Status.Idle : board.Display(now);
        var changed = wanted != _requested;
        // Recheck for a replugged keypad, and keep trying while a restore is owed.
        var due = now - _checked >= Recheck && (wanted != Status.Idle || lights.Painted);
        if (!changed && !due) return;
        _requested = wanted;
        _checked = now;
        Apply(wanted);
    }

    /// <summary>Put the user's own lighting back now. False if a status colour may still be showing.</summary>
    public bool Restore()
    {
        _requested = null; // repaint on the next tick, if there is one
        return Apply(Status.Idle);
    }

    private bool Apply(Status status)
    {
        if (status == Status.Idle && !lights.Painted)
        {
            Problem = null;
            return true;
        }
        var attempts = _port != null ? 2 : 1; // an open connection may just be stale
        for (var attempt = 1; ; attempt++)
        {
            try
            {
                _port ??= connect();
                lights.Apply(_port, status);
                Problem = null;
                return true;
            }
            catch (Exception e) when (e is IOException or InvalidOperationException or UnauthorizedAccessException)
            {
                _port?.Dispose();
                _port = null;
                if (e is IOException && attempt < attempts) continue;
                Problem = e.Message;
                return false;
            }
        }
    }
}
