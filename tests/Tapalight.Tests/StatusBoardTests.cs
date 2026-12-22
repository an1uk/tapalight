using System.Globalization;
using System.Text;
using System.Text.Json;
using Tapalight.Core;

namespace Tapalight.Tests;

public class StatusBoardTests
{
    private readonly StatusBoard _m = new();
    private double _t = 1000;

    private static HookEvent E(string name, string app = "claude", string session = "s1", string turn = "t1",
        string? tool = null, string? call = null, string? agent = null, string? source = null,
        string? notice = null, string[]? tasks = null)
    {
        var d = new Dictionary<string, object?>
        {
            ["app"] = app, ["hook_event_name"] = name, ["session_id"] = session, ["prompt_id"] = turn,
            ["tool_name"] = tool, ["tool_use_id"] = call, ["agent_id"] = agent, ["source"] = source,
            ["notification_type"] = notice, ["background_tasks"] = tasks,
        };
        return HookEvent.Parse(JsonSerializer.SerializeToUtf8Bytes(d))!;
    }

    private static HookEvent Prompt(string turn = "t1", string session = "s1") => E("UserPromptSubmit", session: session, turn: turn);
    private static HookEvent Ask(string turn = "t1", string session = "s1", string? agent = null) =>
        E("PermissionRequest", session: session, turn: turn, tool: "Bash", agent: agent);
    private static HookEvent Pre(string call, string tool = "Bash", string? agent = null) => E("PreToolUse", tool: tool, call: call, agent: agent);
    private static HookEvent Post(string call, string tool = "Bash", string? agent = null) => E("PostToolUse", tool: tool, call: call, agent: agent);
    private static HookEvent Codex(string name, string turn = "t1", string? source = null, string? tool = null, string? call = null) =>
        E(name, app: "codex", session: "h", turn: turn, source: source, tool: tool, call: call);

    private Status Feed(params HookEvent[] events)
    {
        foreach (var e in events) _m.Handle(e, ++_t);
        return _m.Display(_t);
    }

    [Fact] public void Nothing_seen_is_idle() => Assert.Equal(Status.Idle, _m.Display(0));

    [Fact]
    public void Prompt_is_running_and_stop_is_done()
    {
        Assert.Equal(Status.Running, Feed(Prompt()));
        Assert.Equal(Status.Done, Feed(E("Stop")));
    }

    [Fact]
    public void Permission_request_needs_attention_until_that_call_finishes()
    {
        Assert.Equal(Status.Attention, Feed(Prompt(), Pre("a"), Ask()));
        Assert.Equal(Status.Running, Feed(Post("a")));
    }

    [Fact]
    public void Parallel_call_finishing_does_not_clear_attention() =>
        Assert.Equal(Status.Attention, Feed(Prompt(), Pre("r", "Read"), Pre("a"), Ask(), Post("r", "Read"), E("PostToolBatch")));

    [Fact]
    public void Failed_tool_call_clears_its_own_prompt() =>
        Assert.Equal(Status.Running, Feed(Prompt(), Pre("a"), Ask(), E("PostToolUseFailure", tool: "Bash", call: "a")));

    [Fact] public void Interrupt_goes_idle() => Assert.Equal(Status.Idle, Feed(Prompt(), Ask(), E("Interrupt")));

    [Fact]
    public void Late_events_after_interrupt_are_ignored() =>
        Assert.Equal(Status.Idle, Feed(Prompt(), E("Interrupt"), E("Notification", notice: "permission_prompt"), Post("a"), E("Stop")));

    [Fact]
    public void Permission_notification_alone_needs_attention()
    {
        Assert.Equal(Status.Attention, Feed(Prompt(), E("Notification", notice: "permission_prompt")));
        Assert.Equal(Status.Running, Feed(Post("a")));
    }

    [Fact] public void Stop_with_a_subagent_running_stays_running() => Assert.Equal(Status.Running, Feed(Prompt(), E("Stop", tasks: ["subagent"])));
    [Fact] public void Stop_with_only_a_shell_is_done() => Assert.Equal(Status.Done, Feed(Prompt(), E("Stop", tasks: ["shell"])));
    [Fact] public void Stop_failure_is_failed() => Assert.Equal(Status.Failed, Feed(Prompt(), E("StopFailure")));

    [Fact]
    public void Attention_outranks_done_and_done_outranks_running()
    {
        Assert.Equal(Status.Done, Feed(Prompt(session: "a"), E("Stop", session: "a"), Prompt(session: "b")));
        Assert.Equal(Status.Attention, Feed(Ask(session: "b")));
    }

    [Fact]
    public void Done_times_out_so_it_cannot_hide_running()
    {
        Feed(Prompt(session: "a"), E("Stop", session: "a"), Prompt(session: "b"));
        Assert.Equal(Status.Running, _m.Display(_t + StatusBoard.DoneTimeout + 1));
    }

    [Fact]
    public void Stale_running_turn_expires()
    {
        Feed(Prompt());
        Assert.Equal(Status.Idle, _m.Display(_t + StatusBoard.StaleTimeout + 1));
    }

    [Fact]
    public void Codex_fork_helper_never_shows()
    {
        Assert.Equal(Status.Idle, Feed(Codex("SessionStart", source: "fork"), Codex("UserPromptSubmit")));
        Assert.Equal(Status.Idle, Feed(Codex("Interrupt"), Codex("SessionEnd")));
        Assert.Equal(Status.Idle, Feed(Codex("UserPromptSubmit", "t2")));
    }

    [Fact]
    public void Fork_that_asks_or_runs_long_is_shown()
    {
        Feed(Codex("SessionStart", source: "fork"), Codex("UserPromptSubmit"));
        Assert.Equal(Status.Running, _m.Display(_t + StatusBoard.ForkHide + 1));
        Assert.Equal(Status.Attention, Feed(Codex("PermissionRequest", tool: "Bash")));
    }

    [Fact]
    public void Fork_that_uses_a_tool_is_a_real_session() =>
        Assert.Equal(Status.Running, Feed(Codex("SessionStart", source: "fork"), Codex("UserPromptSubmit"), Codex("PreToolUse", tool: "Bash", call: "a")));

    [Fact]
    public void Session_end_removes_and_a_later_prompt_revives()
    {
        Feed(Prompt(), E("Stop"));
        Assert.Equal(Status.Idle, Feed(E("SessionEnd")));
        Assert.Equal(Status.Running, Feed(Prompt("t2")));
    }

    [Fact]
    public void Session_end_right_after_start_is_ignored()
    {
        _m.Handle(Prompt(), 50);
        _m.Handle(E("SessionStart", source: "resume"), 60);
        _m.Handle(E("SessionEnd"), 60.02);
        Assert.Equal(Status.Running, _m.Display(61));
    }

    [Fact] public void Compaction_keeps_a_running_session() => Assert.Equal(Status.Running, Feed(Prompt(), E("SessionStart", source: "compact")));

    [Fact]
    public void Junk_input_is_ignored_and_never_throws()
    {
        foreach (var junk in new[] { "", "nonsense", "5", "null", "[]", "{}", "{\"app\":\"claude\"}",
                     "{\"app\":\"claude\",\"session_id\":[1],\"hook_event_name\":\"Stop\"}", new string('[', 4096) })
            Assert.Null(HookEvent.Parse(Encoding.UTF8.GetBytes(junk)));
        var odd = HookEvent.Parse("{\"app\":\"claude\",\"session_id\":\"s\",\"hook_event_name\":\"Stop\",\"background_tasks\":[[1],5],\"turn_id\":[2]}"u8);
        Assert.NotNull(odd);
        _m.Handle(odd!, 1);
    }

    [Fact]
    public void Work_resuming_after_stop_can_still_ask() =>
        Assert.Equal(Status.Attention, Feed(Prompt(), E("Stop"), Pre("a"), Ask()));

    [Fact]
    public void Another_agents_call_does_not_answer_a_prompt()
    {
        Assert.Equal(Status.Attention, Feed(Prompt(), Pre("a", agent: "A"), Pre("b", agent: "B"), Ask(agent: "A"), Post("b", agent: "B")));
        Assert.Equal(Status.Running, Feed(Post("a", agent: "A")));
    }

    [Fact]
    public void Main_stop_keeps_a_subagents_prompt() =>
        Assert.Equal(Status.Attention, Feed(Prompt(), Ask(agent: "A"), E("Stop", tasks: ["subagent"])));

    [Fact] public void Starting_mid_turn_shows_running() => Assert.Equal(Status.Running, Feed(Post("z")));

    [Fact]
    public void Waiting_and_long_commands_outlast_the_stale_timeout()
    {
        var waiting = new StatusBoard();
        waiting.Handle(Prompt(), 1);
        waiting.Handle(Ask(), 2);
        Assert.Equal(Status.Attention, waiting.Display(StatusBoard.StaleTimeout + 60));
        var busy = new StatusBoard();
        busy.Handle(Prompt(), 1);
        busy.Handle(Pre("a"), 2);
        Assert.Equal(Status.Running, busy.Display(StatusBoard.StaleTimeout + 60));
    }

    [Fact]
    public void Late_event_from_the_previous_turn_does_not_close_the_new_one() =>
        Assert.Equal(Status.Attention, Feed(Prompt("p"), Prompt("q"), E("Interrupt", turn: "p"), Ask("q")));

    [Fact]
    public void Forgetting_an_app_drops_its_sessions_only()
    {
        Feed(Prompt(), Codex("UserPromptSubmit"), Codex("PermissionRequest", tool: "Bash"));
        _m.Forget("codex");
        Assert.Equal(Status.Running, _m.Display(_t));
    }

    [Fact]
    public void Replay_of_real_events()
    {
        int asked = 0;
        foreach (var line in File.ReadLines(Path.Combine(AppContext.BaseDirectory, "events.jsonl")))
        {
            using var doc = JsonDocument.Parse(line);
            var now = DateTimeOffset.Parse(doc.RootElement.GetProperty("time").GetString()!, CultureInfo.InvariantCulture).ToUnixTimeMilliseconds() / 1000.0;
            var e = HookEvent.Parse(Encoding.UTF8.GetBytes(line))!;
            _m.Handle(e, now);
            var own = _m.SessionStatus(e.App, e.SessionId, now);
            if (e.Name == "PermissionRequest") { asked++; Assert.Equal(Status.Attention, own); }
            if (e.Name == "Interrupt") Assert.Equal(Status.Idle, own);
            if (e.App == "codex" && e.SessionId != "a0a28e1b") Assert.Equal(Status.Idle, own);
        }
        Assert.Equal(6, asked);
    }
}
