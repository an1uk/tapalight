using System.Collections.Concurrent;
using System.Net;
using System.Net.Sockets;
using Tapalight.Core;

namespace Tapalight;

/// <summary>One thread owns the status board and the keypad; everything else posts work to it.</summary>
internal sealed class Engine : IDisposable
{
    private readonly BlockingCollection<Action> _work = [];
    private readonly StatusBoard _board = new();
    private readonly Controller _controller;
    private readonly UdpClient _udp;
    private readonly Thread _thread;
    private bool _asleep;
    private double _quietUntil;

    /// <summary>Raised on the engine thread after anything that may have changed the status.</summary>
    public event Action<Status, bool, string?>? Changed;

    /// <summary>Throws SocketException if the port is taken.</summary>
    public Engine(int port, string dataFolder, Func<ILedPort> connect)
    {
        var lights = new KeypadLights(new LightingStore(Path.Combine(dataFolder, "lighting.json")));
        _controller = new Controller(_board, lights, connect);
        _udp = new UdpClient(new IPEndPoint(IPAddress.Loopback, port));
        _thread = new Thread(Run) { IsBackground = true, Name = "engine" };
    }

    // Monotonic: changing the clock must not freeze rechecks or timeouts.
    private static double Now => Environment.TickCount64 / 1000.0;

    public void Start()
    {
        _thread.Start();
        new Thread(Listen) { IsBackground = true, Name = "listener" }.Start();
    }

    public void SetPaused(bool paused) => Post(() => _controller.Paused = paused);
    public void Forget(AiApp app) => Post(() => _board.Forget(app == AiApp.Claude ? "claude" : "codex"));

    /// <summary>Before sleep: restore, and paint nothing until <see cref="Wake"/>.</summary>
    public void Sleep() => Call(() => { _asleep = true; _controller.Restore(); });
    public void Wake() => Post(() => _asleep = false);

    /// <summary>Sign-out or shutdown may still be cancelled, so stay quiet only for a while.</summary>
    public void EndingSession() => Call(() => { _quietUntil = Now + 60; _controller.Restore(); });

    /// <summary>Restore the user's lighting and stop. False if a colour may still be showing.</summary>
    public bool Stop()
    {
        var restored = false;
        var answered = Call(() => { restored = _controller.Restore(); _asleep = true; });
        _work.CompleteAdding();
        _udp.Dispose();
        return answered && restored;
    }

    private void Post(Action action)
    {
        if (!_work.IsAddingCompleted) _work.Add(action);
    }

    private bool Call(Action action)
    {
        if (_work.IsAddingCompleted) return false;
        var done = new ManualResetEventSlim();
        Post(() => { action(); done.Set(); });
        return done.Wait(TimeSpan.FromSeconds(8));
    }

    private void Run()
    {
        while (!_work.IsCompleted)
        {
            string? fault = null;
            try
            {
                if (_work.TryTake(out var action, 1000)) action();
                if (_asleep || Now < _quietUntil || _work.IsCompleted) continue;
                _controller.Tick(Now);
            }
            catch (Exception e) // the app must stay up, or a status colour is left on the keypad
            {
                fault = e.Message;
            }
            Changed?.Invoke(_controller.Shown, _controller.Paused, fault ?? _controller.Problem);
        }
    }

    private void Listen()
    {
        var from = new IPEndPoint(IPAddress.Loopback, 0);
        while (!_work.IsAddingCompleted)
        {
            try
            {
                if (HookEvent.Parse(_udp.Receive(ref from)) is { } e) Post(() => _board.Handle(e, Now));
            }
            catch (SocketException) { } // an oversized or broken datagram
            catch (ObjectDisposedException) { return; }
            catch (InvalidOperationException) { return; } // stopping
        }
    }

    public void Dispose() => _udp.Dispose();
}
