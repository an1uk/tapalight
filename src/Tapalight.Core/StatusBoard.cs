namespace Tapalight.Core;

/// <summary>In priority order: a higher value wins when several sessions differ.</summary>
public enum Status { Idle, Running, Done, Failed, Attention }

/// <summary>Turns hook events into one status. No clock, no I/O: time is passed in, in seconds.</summary>
public sealed class StatusBoard
{
    public const double DoneTimeout = 120;      // then "done" or "failed" counts as seen
    public const double StaleTimeout = 1800;    // a running turn with no open call and no events
    public const double ForkHide = 15;          // Codex helper forks are gone within seconds
    public const double WaitTimeout = 8 * 3600; // waiting for you, or in a long command, is normally silent

    private sealed record Ask(string? Call, string? Tool, string? Agent);

    private sealed class Session
    {
        public Status State;
        public double Since, Seen;
        public double? Started;
        public string? Turn, Previous;
        public readonly HashSet<string> Stopped = []; // ended by Stop; new tool work can reopen
        public readonly HashSet<string> Aborted = []; // ended by Interrupt; late events ignored
        public readonly List<(string Id, string? Tool, string? Agent)> Calls = [];
        public readonly List<Ask> Pending = [];
        public bool Fork, Proven;

        public void Set(Status state, double now)
        {
            if (state != State) { State = state; Since = now; }
            if (state != Status.Attention) Pending.Clear();
        }
    }

    private readonly Dictionary<(string App, string Id), Session> _sessions = [];
    private readonly HashSet<(string App, string Id)> _forks = []; // remembered after SessionEnd

    public void Forget(string app)
    {
        foreach (var key in _sessions.Keys.Where(k => k.App == app).ToList()) _sessions.Remove(key);
    }

    public void Handle(HookEvent e, double now)
    {
        var key = (e.App, e.SessionId);
        _sessions.TryGetValue(key, out var s);

        if (e.Name == "SessionEnd")
        {
            // Claude sends one right after SessionStart when it resumes a session.
            if (s != null && !(s.Started is { } started && now - started < 1)) _sessions.Remove(key);
            return;
        }
        if (s == null) _sessions[key] = s = new Session { Since = now, Fork = _forks.Contains(key) };
        s.Seen = now;

        var turn = e.TurnId;
        if (e.Name == "SessionStart")
        {
            if (e.Source != "compact") s.Started = now;
            if (e.App == "codex" && e.Source == "fork") { _forks.Add(key); s.Fork = true; }
            return;
        }
        if (e.Name == "UserPromptSubmit")
        {
            (s.Previous, s.Turn) = (s.Turn, turn);
            if (turn != null) { s.Stopped.Remove(turn); s.Aborted.Remove(turn); }
            s.Calls.Clear();
            s.Pending.Clear();
            s.Set(Status.Running, now);
            s.Since = now;
            return;
        }
        if (turn != null && s.Aborted.Contains(turn)) return;

        if (e.Name is "PreToolUse" or "PermissionRequest" or "Elicitation")
        {
            if (turn != null) s.Stopped.Remove(turn);
            s.Proven = true;
            if (s.State is Status.Idle or Status.Done or Status.Failed)
            {
                s.Turn = turn ?? s.Turn;
                s.Set(Status.Running, now);
            }
            if (e.Name == "PreToolUse")
            {
                if (e.ToolUseId is { } id)
                {
                    s.Calls.RemoveAll(c => c.Id == id);
                    s.Calls.Add((id, e.ToolName, e.AgentId));
                }
            }
            else
            {
                var match = s.Calls.LastOrDefault(c => c.Tool == e.ToolName && c.Agent == e.AgentId && s.Pending.All(p => p.Call != c.Id));
                s.Pending.Add(new Ask(match.Id, e.ToolName, e.AgentId));
                s.Set(Status.Attention, now);
            }
            return;
        }
        if (turn != null && s.Stopped.Contains(turn)) return;

        switch (e.Name)
        {
            case "Notification":
                if (e.NotificationType is "permission_prompt" or "elicitation_dialog" && s.State == Status.Running)
                {
                    s.Pending.Add(new Ask(null, null, null));
                    s.Set(Status.Attention, now);
                }
                break;
            case "PostToolUse" or "PostToolUseFailure" or "PermissionDenied" or "PostToolBatch":
                s.Calls.RemoveAll(c => c.Id == e.ToolUseId);
                if (s.State == Status.Idle) // started listening part-way through a turn
                {
                    s.Turn = turn ?? s.Turn;
                    s.Set(Status.Running, now);
                }
                else if (s.State == Status.Attention && e.Name != "PostToolBatch")
                {
                    s.Pending.RemoveAll(p => p.Call != null ? p.Call == e.ToolUseId
                        : p.Tool == null || (p.Tool == e.ToolName && p.Agent == e.AgentId));
                    if (s.Pending.Count == 0) s.Set(Status.Running, now);
                }
                break;
            case "ElicitationResult":
                if (s.State == Status.Attention) s.Set(Status.Running, now);
                break;
            case "Stop" or "StopFailure" or "Interrupt":
                End(s, e, now);
                break;
        }
    }

    private static void End(Session s, HookEvent e, double now)
    {
        var ended = e.Name == "Interrupt" ? s.Aborted : s.Stopped;
        if (e.TurnId is { } turn && turn == s.Previous && turn != s.Turn)
        {
            ended.Add(turn); // arrived after the next prompt
            return;
        }
        // A dev server left running (shell, monitor) must not block "done"; a subagent must.
        if (e.Name == "Stop" && e.BackgroundTasks.Any(t => t is not ("shell" or "monitor")))
        {
            s.Pending.RemoveAll(p => p.Agent == null); // a subagent may still be asking
            if (s.Pending.Count == 0) s.Set(Status.Running, now);
            return;
        }
        if (e.Name == "Stop") s.Proven = true;
        if (s.Turn != null) ended.Add(s.Turn);
        s.Calls.Clear();
        s.Set(e.Name switch { "Stop" => Status.Done, "StopFailure" => Status.Failed, _ => Status.Idle }, now);
    }

    private static Status Visible(Session s, double now)
    {
        if (s.State is Status.Done or Status.Failed && now - s.Since > DoneTimeout) return Status.Idle;
        if (s.State is Status.Running or Status.Attention)
        {
            var limit = s.State == Status.Attention || s.Calls.Count > 0 ? WaitTimeout : StaleTimeout;
            if (now - s.Seen > limit) return Status.Idle;
        }
        if (s is { Fork: true, State: Status.Running, Proven: false } && now - s.Since <= ForkHide) return Status.Idle;
        return s.State;
    }

    public Status SessionStatus(string app, string session, double now) =>
        _sessions.TryGetValue((app, session), out var s) ? Visible(s, now) : Status.Idle;

    public Status Display(double now) =>
        _sessions.Values.Select(s => Visible(s, now)).DefaultIfEmpty(Status.Idle).Max();
}
