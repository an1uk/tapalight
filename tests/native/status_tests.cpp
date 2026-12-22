// Ported from StatusBoardTests.cs, plus the adjustable done timeout. No rule names a tool: these tests
// mark a fork's SessionStart as a provisional helper themselves.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>

#include "check.h"
#include "core/json.h"
#include "core/status.h"

using namespace tl;

namespace {

struct Fields {
    const char *app = "claude", *session = "s1", *turn = "t1";
    const char *tool = nullptr, *call = nullptr, *agent = nullptr, *source = nullptr, *notice = nullptr;
    std::initializer_list<const char *> tasks = {};
};

Json text(const char *value) {
    Json json;
    if (value) {
        json.kind = Json::Kind::String;
        json.text = value;
    }
    return json;
}

Event E(const char *name, Fields f = {}) {
    Json message;
    message.kind = Json::Kind::Object;
    message.members = {{"app", text(f.app)},          {"hook_event_name", text(name)},
                       {"session_id", text(f.session)}, {"prompt_id", text(f.turn)},
                       {"tool_name", text(f.tool)},   {"tool_use_id", text(f.call)},
                       {"agent_id", text(f.agent)},   {"source", text(f.source)},
                       {"notification_type", text(f.notice)}};
    Json tasks;
    tasks.kind = Json::Kind::Array;
    for (const char *task : f.tasks) tasks.items.push_back(text(task));
    message.members.emplace_back("background_tasks", std::move(tasks));
    return parseEvent(writeJson(message, "\n")).value();
}

Event Prompt(const char *turn = "t1", const char *session = "s1") {
    return E("UserPromptSubmit", {.session = session, .turn = turn});
}
Event Ask(const char *turn = "t1", const char *session = "s1", const char *agent = nullptr) {
    return E("PermissionRequest", {.session = session, .turn = turn, .tool = "Bash", .agent = agent});
}
Event Pre(const char *call, const char *tool = "Bash", const char *agent = nullptr) {
    return E("PreToolUse", {.tool = tool, .call = call, .agent = agent});
}
Event Post(const char *call, const char *tool = "Bash", const char *agent = nullptr) {
    return E("PostToolUse", {.tool = tool, .call = call, .agent = agent});
}
Event Codex(const char *name, const char *turn = "t1", const char *source = nullptr, const char *tool = nullptr,
            const char *call = nullptr) {
    Event e = E(name, {.app = "codex", .session = "h", .turn = turn, .tool = tool, .call = call, .source = source});
    e.provisionalHelper = e.name == "SessionStart" && e.source == "fork";
    return e;
}

struct Board {
    StatusBoard m;
    double t = 1000;

    Status Feed(std::initializer_list<Event> events) {
        for (const auto &e : events) m.handle(e, ++t);
        return m.display(t);
    }
};

// "2026-12-22T02:36:27.513+00:00" as seconds since 1970, or a negative number for another shape.
double seconds(const std::string &time) {
    int year = 0, month = 0, day = 0, hour = 0, minute = 0;
    double second = 0;
    if (std::sscanf(time.c_str(), "%d-%d-%dT%d:%d:%lf", &year, &month, &day, &hour, &minute, &second) != 6 ||
        !time.ends_with("+00:00"))
        return -1;
    using namespace std::chrono;
    const sys_days date{std::chrono::year{year} / month / day};
    return date.time_since_epoch().count() * 86400.0 + hour * 3600 + minute * 60 + second;
}

}  // namespace

TEST(Nothing_seen_is_idle) { CHECK(StatusBoard{}.display(0) == Status::Idle); }

TEST(Prompt_is_running_and_stop_is_done) {
    Board b;
    CHECK(b.Feed({Prompt()}) == Status::Running);
    CHECK(b.Feed({E("Stop")}) == Status::Done);
}

TEST(Permission_request_needs_attention_until_that_call_finishes) {
    Board b;
    CHECK(b.Feed({Prompt(), Pre("a"), Ask()}) == Status::Attention);
    CHECK(b.Feed({Post("a")}) == Status::Running);
}

TEST(Parallel_call_finishing_does_not_clear_attention) {
    Board b;
    CHECK(b.Feed({Prompt(), Pre("r", "Read"), Pre("a"), Ask(), Post("r", "Read"), E("PostToolBatch")}) ==
          Status::Attention);
}

TEST(Failed_tool_call_clears_its_own_prompt) {
    Board b;
    CHECK(b.Feed({Prompt(), Pre("a"), Ask(), E("PostToolUseFailure", {.tool = "Bash", .call = "a"})}) ==
          Status::Running);
}

TEST(Interrupt_goes_idle) {
    Board b;
    CHECK(b.Feed({Prompt(), Ask(), E("Interrupt")}) == Status::Idle);
}

TEST(Late_events_after_interrupt_are_ignored) {
    Board b;
    CHECK(b.Feed({Prompt(), E("Interrupt"), E("Notification", {.notice = "permission_prompt"}), Post("a"),
                  E("Stop")}) == Status::Idle);
}

TEST(Permission_notification_alone_needs_attention) {
    Board b;
    CHECK(b.Feed({Prompt(), E("Notification", {.notice = "permission_prompt"})}) == Status::Attention);
    CHECK(b.Feed({Post("a")}) == Status::Running);
}

TEST(Stop_with_a_subagent_running_stays_running) {
    Board b;
    CHECK(b.Feed({Prompt(), E("Stop", {.tasks = {"subagent"}})}) == Status::Running);
}

TEST(Stop_with_only_a_shell_is_done) {
    Board b;
    CHECK(b.Feed({Prompt(), E("Stop", {.tasks = {"shell"}})}) == Status::Done);
}

TEST(Stop_failure_is_failed) {
    Board b;
    CHECK(b.Feed({Prompt(), E("StopFailure")}) == Status::Failed);
}

TEST(Attention_outranks_done_and_done_outranks_running) {
    Board b;
    CHECK(b.Feed({Prompt("t1", "a"), E("Stop", {.session = "a"}), Prompt("t1", "b")}) == Status::Done);
    CHECK(b.Feed({Ask("t1", "b")}) == Status::Attention);
}

TEST(Done_times_out_so_it_cannot_hide_running) {
    Board b;
    b.Feed({Prompt("t1", "a"), E("Stop", {.session = "a"}), Prompt("t1", "b")});
    CHECK(b.m.display(b.t + 120 + 1) == Status::Running);
}

TEST(done_timeout_is_adjustable) {
    Board b;
    b.m.setDoneTimeout(600, b.t);
    b.Feed({Prompt(), E("Stop")});
    CHECK(b.m.display(b.t + 599) == Status::Done);
    CHECK(b.m.display(b.t + 601) == Status::Idle);
}

TEST(Stale_running_turn_expires) {
    Board b;
    b.Feed({Prompt()});
    CHECK(b.m.display(b.t + 1800 + 1) == Status::Idle);
}

TEST(Codex_fork_helper_never_shows) {
    Board b;
    CHECK(b.Feed({Codex("SessionStart", "t1", "fork"), Codex("UserPromptSubmit")}) == Status::Idle);
    CHECK(b.Feed({Codex("Interrupt"), Codex("SessionEnd")}) == Status::Idle);
    CHECK(b.Feed({Codex("UserPromptSubmit", "t2")}) == Status::Idle);
}

TEST(Fork_that_asks_or_runs_long_is_shown) {
    Board b;
    b.Feed({Codex("SessionStart", "t1", "fork"), Codex("UserPromptSubmit")});
    CHECK(b.m.display(b.t + 15 + 1) == Status::Running);
    CHECK(b.Feed({Codex("PermissionRequest", "t1", nullptr, "Bash")}) == Status::Attention);
}

TEST(Fork_that_uses_a_tool_is_a_real_session) {
    Board b;
    CHECK(b.Feed({Codex("SessionStart", "t1", "fork"), Codex("UserPromptSubmit"),
                  Codex("PreToolUse", "t1", nullptr, "Bash", "a")}) == Status::Running);
}

TEST(Session_end_removes_and_a_later_prompt_revives) {
    Board b;
    b.Feed({Prompt(), E("Stop")});
    CHECK(b.Feed({E("SessionEnd")}) == Status::Idle);
    CHECK(b.Feed({Prompt("t2")}) == Status::Running);
}

TEST(Session_end_right_after_start_is_ignored) {
    StatusBoard m;
    m.handle(Prompt(), 50);
    m.handle(E("SessionStart", {.source = "resume"}), 60);
    m.handle(E("SessionEnd"), 60.02);
    CHECK(m.display(61) == Status::Running);
}

TEST(Compaction_keeps_a_running_session) {
    Board b;
    CHECK(b.Feed({Prompt(), E("SessionStart", {.source = "compact"})}) == Status::Running);
}

TEST(Junk_input_is_ignored_and_never_throws) {
    const std::string deep(4096, '[');
    for (const std::string_view junk :
         {std::string_view(""), std::string_view("nonsense"), std::string_view("5"), std::string_view("null"),
          std::string_view("[]"), std::string_view("{}"), std::string_view("{\"app\":\"claude\"}"),
          std::string_view("{\"app\":\"claude\",\"session_id\":[1],\"hook_event_name\":\"Stop\"}"),
          std::string_view(deep)})
        CHECK(!parseEvent(junk));
    const auto odd = parseEvent(
        "{\"app\":\"claude\",\"session_id\":\"s\",\"hook_event_name\":\"Stop\",\"background_tasks\":[[1],5],"
        "\"turn_id\":[2]}");
    REQUIRE(odd);
    StatusBoard m;
    m.handle(*odd, 1);
}

TEST(Work_resuming_after_stop_can_still_ask) {
    Board b;
    CHECK(b.Feed({Prompt(), E("Stop"), Pre("a"), Ask()}) == Status::Attention);
}

TEST(Another_agents_call_does_not_answer_a_prompt) {
    Board b;
    CHECK(b.Feed({Prompt(), Pre("a", "Bash", "A"), Pre("b", "Bash", "B"), Ask("t1", "s1", "A"),
                  Post("b", "Bash", "B")}) == Status::Attention);
    CHECK(b.Feed({Post("a", "Bash", "A")}) == Status::Running);
}

TEST(Main_stop_keeps_a_subagents_prompt) {
    Board b;
    CHECK(b.Feed({Prompt(), Ask("t1", "s1", "A"), E("Stop", {.tasks = {"subagent"}})}) == Status::Attention);
}

TEST(Starting_mid_turn_shows_running) {
    Board b;
    CHECK(b.Feed({Post("z")}) == Status::Running);
}

TEST(Waiting_and_long_commands_outlast_the_stale_timeout) {
    StatusBoard waiting;
    waiting.handle(Prompt(), 1);
    waiting.handle(Ask(), 2);
    CHECK(waiting.display(1800 + 60) == Status::Attention);
    StatusBoard busy;
    busy.handle(Prompt(), 1);
    busy.handle(Pre("a"), 2);
    CHECK(busy.display(1800 + 60) == Status::Running);
}

TEST(Late_event_from_the_previous_turn_does_not_close_the_new_one) {
    Board b;
    CHECK(b.Feed({Prompt("p"), Prompt("q"), E("Interrupt", {.turn = "p"}), Ask("q")}) == Status::Attention);
}

TEST(Forgetting_an_app_drops_its_sessions_only) {
    Board b;
    b.Feed({Prompt(), Codex("UserPromptSubmit"), Codex("PermissionRequest", "t1", nullptr, "Bash")});
    b.m.forget("codex");
    CHECK(b.m.display(b.t) == Status::Running);
}

TEST(Replay_of_real_events) {
    std::ifstream file("tests/native/events.jsonl");  // build.ps1 runs the tests from the repo root
    REQUIRE(file.is_open());
    StatusBoard m;
    int asked = 0;
    for (std::string line; std::getline(file, line);) {
        auto doc = parseJson(line);
        REQUIRE(doc);
        const Json *time = doc->find("time");
        REQUIRE(time);
        const double now = seconds(time->text);
        REQUIRE(now > 0);
        auto e = parseEvent(line);
        REQUIRE(e);
        e->provisionalHelper = e->name == "SessionStart" && e->source == "fork";
        m.handle(*e, now);
        const Status own = m.sessionStatus(e->tool, e->session, now);
        if (e->name == "PermissionRequest") {
            ++asked;
            CHECK(own == Status::Attention);
        }
        if (e->name == "Interrupt") CHECK(own == Status::Idle);
        if (e->tool == "codex" && e->session != "a0a28e1b") CHECK(own == Status::Idle);
    }
    CHECK(asked == 6);
}

TEST(a_status_that_has_cleared_stays_cleared_when_the_timeout_is_raised) {
    for (const char *end : {"Stop", "StopFailure"}) {
        Board b;
        b.Feed({Prompt(), E(end)});
        CHECK(b.m.display(b.t + 121) == Status::Idle);
        b.m.setDoneTimeout(600, b.t + 121);
        CHECK(b.m.display(b.t + 122) == Status::Idle);
        // The next turn is shown for the new time.
        b.t += 130;
        b.Feed({Prompt("t2"), E(end, {.turn = "t2"})});
        CHECK(b.m.display(b.t + 599) != Status::Idle);
    }
}

TEST(only_the_500_most_recently_seen_sessions_are_kept) {
    StatusBoard m;
    double t = 0;
    const auto prompt = [&](const std::string &session) { m.handle(Prompt("t1", session.c_str()), ++t); };
    for (int i = 0; i < 500; i++) prompt("s" + std::to_string(i));
    prompt("s0");  // seen again
    prompt("new");
    CHECK(m.sessionStatus("claude", "s0", t) == Status::Running);
    CHECK(m.sessionStatus("claude", "s1", t) == Status::Idle);
    CHECK(m.sessionStatus("claude", "s2", t) == Status::Running);
    CHECK(m.sessionStatus("claude", "new", t) == Status::Running);
}

TEST(only_the_500_most_recently_seen_forks_are_remembered) {
    StatusBoard m;
    double t = 0;
    const auto send = [&](const char *name, const std::string &session) {
        Event e = E(name, {.app = "codex", .session = session.c_str()});
        e.provisionalHelper = e.name == "SessionStart";
        m.handle(e, ++t);
    };
    const auto fork = [&](const std::string &session) {
        send("SessionStart", session);
        t += 2;
        send("SessionEnd", session);
    };
    for (int i = 0; i < 501; i++) fork("f" + std::to_string(i));
    send("UserPromptSubmit", "f1");  // still remembered, so still hidden
    CHECK(m.sessionStatus("codex", "f1", t) == Status::Idle);
    send("UserPromptSubmit", "f0");  // forgotten
    CHECK(m.sessionStatus("codex", "f0", t) == Status::Running);
}

TEST(sessions_are_listed_most_urgent_first_then_latest_seen) {
    StatusBoard m;
    CHECK(m.sessions(0).empty());
    m.handle(Prompt("t1", "asks"), 1);
    m.handle(Ask("t1", "asks"), 2);
    m.handle(Prompt("t1", "done"), 3);
    m.handle(E("Stop", {.session = "done"}), 4);
    m.handle(Prompt("t1", "failed"), 5);
    m.handle(E("StopFailure", {.session = "failed"}), 6);
    m.handle(Prompt("t1", "runs"), 7);
    m.handle(Codex("UserPromptSubmit"), 8);
    m.handle(Prompt("t1", "stopped"), 9);
    m.handle(E("Interrupt", {.session = "stopped"}), 10);
    m.handle(Prompt("t1", "asks later"), 11);
    m.handle(Ask("t1", "asks later"), 12);

    const auto listed = m.sessions(13);
    const struct {
        const char *tool, *session;
        Status status;
        double seen;
    } expected[] = {{"claude", "asks later", Status::Attention, 12}, {"claude", "asks", Status::Attention, 2},
                    {"claude", "failed", Status::Failed, 6},         {"claude", "done", Status::Done, 4},
                    {"codex", "h", Status::Running, 8},              {"claude", "runs", Status::Running, 7}};
    REQUIRE(listed.size() == std::size(expected));
    for (size_t i = 0; i < listed.size(); i++) {
        CHECK(listed[i].tool == expected[i].tool);
        CHECK(listed[i].session == expected[i].session);
        CHECK(listed[i].status == expected[i].status);
        CHECK(listed[i].seen == expected[i].seen);
    }
    CHECK(m.sessions(6 + 121).size() == 4);  // the finished ones have timed out
}

TEST(a_hidden_helper_fork_is_not_listed_until_it_proves_real) {
    Board b;
    b.Feed({Codex("SessionStart", "t1", "fork"), Codex("UserPromptSubmit")});
    CHECK(b.m.sessions(b.t).empty());
    b.Feed({Codex("PermissionRequest", "t1", nullptr, "Bash")});
    REQUIRE(b.m.sessions(b.t).size() == 1);
    CHECK(b.m.sessions(b.t)[0].status == Status::Attention);
}

TEST(clearing_the_finished_leaves_what_runs_or_asks) {
    Board b;
    b.Feed({Prompt("t1", "asks"), Ask("t1", "asks"), Prompt("t1", "runs"), Prompt("t1", "done"),
            E("Stop", {.session = "done"}), Prompt("t1", "failed"), E("StopFailure", {.session = "failed"})});
    b.m.clearFinished(b.t);
    CHECK(b.m.sessionStatus("claude", "asks", b.t) == Status::Attention);
    CHECK(b.m.sessionStatus("claude", "runs", b.t) == Status::Running);
    CHECK(b.m.sessionStatus("claude", "done", b.t) == Status::Idle);
    CHECK(b.m.sessionStatus("claude", "failed", b.t) == Status::Idle);
    CHECK(b.m.sessions(b.t).size() == 2);

    // Seen for good, even if the time is raised; the next turn is shown again.
    b.m.setDoneTimeout(600, b.t);
    CHECK(b.m.sessionStatus("claude", "done", b.t) == Status::Idle);
    b.Feed({Prompt("t2", "done"), E("Stop", {.session = "done", .turn = "t2"})});
    CHECK(b.m.sessionStatus("claude", "done", b.t) == Status::Done);
    // One that was running when the others were cleared still shows its end.
    b.Feed({E("Stop", {.session = "runs"})});
    CHECK(b.m.sessionStatus("claude", "runs", b.t) == Status::Done);
}
