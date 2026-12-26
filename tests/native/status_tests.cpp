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
    const char *folder = nullptr, *host = nullptr;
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
                       {"notification_type", text(f.notice)}, {"folder", text(f.folder)},
                       {"host", text(f.host)}};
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

TEST(Parallel_calls_of_the_same_tool_use_the_request_id_in_either_completion_order) {
    for (bool otherFirst : {false, true}) {
        Board b;
        CHECK(b.Feed({Prompt(), Pre("a"), Pre("b"), E("PermissionRequest", {.tool = "Bash", .call = "a"})}) ==
              Status::Attention);
        if (otherFirst) CHECK(b.Feed({Post("b")}) == Status::Attention);
        CHECK(b.Feed({Post("a")}) == Status::Running);
    }
}

TEST(A_permission_with_an_id_does_not_need_a_matching_pre_tool_event) {
    Board b;
    CHECK(b.Feed({Prompt(), Pre("b"), E("PermissionRequest", {.tool = "Bash", .call = "a"}), Post("b")}) ==
          Status::Attention);
    CHECK(b.Feed({Post("a")}) == Status::Running);
}

TEST(Answering_a_question_keeps_an_outstanding_permission_and_vice_versa) {
    for (bool questionFirst : {false, true}) {
        Board b;
        const Event answer = E("ElicitationResult");
        CHECK(b.Feed({Prompt(), Pre("a"), Ask(), E("Elicitation")}) == Status::Attention);
        CHECK(b.Feed({questionFirst ? answer : Post("a")}) == Status::Attention);
        CHECK(b.Feed({questionFirst ? Post("a") : answer}) == Status::Running);
    }
}

TEST(Only_the_matching_question_is_answered) {
    Board b;
    CHECK(b.Feed({Prompt(), E("Elicitation", {.call = "1"}), E("Elicitation", {.call = "2"}),
                  E("ElicitationResult", {.call = "2"}), E("ElicitationResult", {.call = "2"})}) == Status::Attention);
    CHECK(b.Feed({E("ElicitationResult", {.call = "1"})}) == Status::Running);
    CHECK(b.Feed({E("Notification", {.notice = "elicitation_dialog"}), E("ElicitationResult")}) == Status::Running);
}

TEST(Failed_tool_call_clears_its_own_prompt) {
    Board b;
    CHECK(b.Feed({Prompt(), Pre("a"), Ask(), E("PostToolUseFailure", {.tool = "Bash", .call = "a"})}) ==
          Status::Running);
}

TEST(A_nickname_belongs_to_one_tools_session_across_turns_and_is_lost_on_session_end) {
    StatusBoard board;
    board.nickname("claude", "s1", L"Too soon", 0);
    board.handle(Prompt(), 1);
    CHECK(board.sessions(1).at(0).nickname.empty());
    board.nickname("claude", "s1", L"Login fix", 2);
    board.handle(E("UserPromptSubmit", {.app = "codex"}), 3);
    board.handle(Prompt("t2"), 4);
    const auto both = board.sessions(4);
    REQUIRE(both.size() == 2);
    CHECK(both[0].tool == "claude" && both[0].nickname == L"Login fix");
    CHECK(both[1].tool == "codex" && both[1].nickname.empty());
    board.nickname("claude", "s1", {}, 5);
    CHECK(board.sessions(5).at(0).nickname.empty());
    board.nickname("claude", "s1", L"Another name", 6);
    board.handle(E("SessionEnd"), 7);
    board.handle(Prompt("t3"), 8);
    CHECK(board.sessions(8).at(0).nickname.empty());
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

TEST(only_visible_requests_contribute_their_kind_to_a_mixed_wait) {
    Board b;
    auto permission = Ask();
    permission.quietFor = 10;
    b.Feed({Prompt(), permission, E("Elicitation")});
    auto visible = b.m.sessions(b.t).at(0).requests;
    REQUIRE(visible.size() == 1);
    CHECK(visible[0].question);
    b.t += 10;
    visible = b.m.sessions(b.t).at(0).requests;
    REQUIRE(visible.size() == 2);
    CHECK(!visible[0].question && visible[1].question);
    b.Feed({E("ElicitationResult")});
    visible = b.m.sessions(b.t).at(0).requests;
    REQUIRE(visible.size() == 1);
    CHECK(!visible[0].question);
}

TEST(dismissing_a_result_cannot_clear_another_chat_or_a_later_result_even_on_the_same_tick) {
    StatusBoard board;
    board.handle(E("Stop"), 0);
    const auto first = board.sessions(0).at(0).completion;
    REQUIRE(first != 0);
    board.handle(E("StopFailure", {.session = "other"}), 0);
    board.handle(Ask("t1", "waiting"), 0);
    board.dismissFinished({0, first});
    CHECK(board.sessionStatus("claude", "s1", 0) == Status::Idle);
    CHECK(board.sessionStatus("claude", "other", 0) == Status::Failed);
    CHECK(board.sessionStatus("claude", "waiting", 0) == Status::Attention);
    board.handle(Prompt("t2"), 0);
    board.handle(E("Stop", {.turn = "t2"}), 0);
    board.dismissFinished({first});
    CHECK(board.sessionStatus("claude", "s1", 0) == Status::Done);
    board.handle(E("SessionEnd"), 0);
    board.handle(E("Stop"), 0);
    board.dismissFinished({first});
    CHECK(board.sessionStatus("claude", "s1", 0) == Status::Done);
}

TEST(repeated_stop_stays_dismissed_but_a_distinct_turn_without_a_prompt_is_new) {
    Board b;
    b.Feed({E("Stop")});
    const auto first = b.m.sessions(b.t).at(0).completion;
    b.m.dismissFinished({first});
    CHECK(b.Feed({E("Stop")}) == Status::Idle);
    CHECK(b.Feed({E("Stop", {.turn = "next"})}) == Status::Done);
    CHECK(b.m.sessions(b.t).at(0).completion != first);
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

namespace {

// The one session there is.
SessionInfo only(const StatusBoard &board, double now) {
    const auto all = board.sessions(now);
    REQUIRE(all.size() == 1);
    return all[0];
}

}  // namespace

TEST(a_session_has_the_folder_of_its_last_prompt) {
    StatusBoard m;
    m.handle(E("PreToolUse", {.call = "c0", .folder = "found"}), 1);  // it was running before Tapalight was
    CHECK(only(m, 1).folder == "found");
    m.handle(E("SessionStart", {.source = "startup", .folder = "a"}), 2);
    CHECK(only(m, 2).folder == "a");
    m.handle(E("UserPromptSubmit", {.folder = "b"}), 3);
    CHECK(only(m, 3).folder == "b");
    m.handle(E("PreToolUse", {.call = "c1", .folder = "c"}), 4);
    CHECK(only(m, 4).folder == "b");
}

TEST(a_sub_agent_does_not_move_its_chat) {
    StatusBoard m;
    m.handle(E("PreToolUse", {.call = "c1", .agent = "a1", .folder = "theirs"}), 1);
    CHECK(only(m, 1).folder.empty());
    m.handle(E("UserPromptSubmit", {.agent = "a1", .folder = "theirs"}), 2);
    CHECK(only(m, 2).folder.empty());
}

TEST(a_message_without_a_folder_or_host_keeps_what_is_known) {
    StatusBoard m;
    m.handle(E("UserPromptSubmit", {.folder = "shop", .host = "local_1"}), 1);
    m.handle(E("UserPromptSubmit", {.turn = "t2"}), 2);
    CHECK(only(m, 2).folder == "shop");
    CHECK(only(m, 2).host == "local_1");
    m.handle(E("PreToolUse", {.turn = "t2", .call = "c1", .host = "local_2"}), 3);
    CHECK(only(m, 3).host == "local_2");
}

TEST(a_folder_or_host_that_no_hook_of_ours_sends_is_not_kept) {
    const std::string longest(255, 'a'), longer(256, 'a');
    StatusBoard m;
    for (const char *odd : {longer.c_str(), "new\nline", "a/b", "a\\b", "a\x7F"}) {
        m.handle(E("UserPromptSubmit", {.folder = odd}), 1);
        CHECK(only(m, 1).folder.empty());
    }
    m.handle(E("UserPromptSubmit", {.folder = longest.c_str(), .host = longer.c_str()}), 2);
    CHECK(only(m, 2).folder == longest);
    CHECK(only(m, 2).host.empty());
}

TEST(a_wait_is_counted_from_when_it_was_first_shown) {
    StatusBoard m;
    m.handle(Prompt(), 5);
    CHECK(only(m, 6).since == 5);
    m.handle(Pre("c1"), 9);
    m.handle(Ask(), 10);
    CHECK(only(m, 11).since == 10);
    CHECK(only(m, 11).asked == 10);
    m.handle(Pre("c2"), 19);
    m.handle(Ask(), 20);
    CHECK(only(m, 21).since == 10);
    CHECK(only(m, 21).asked == 20);
    m.handle(Post("c1"), 30);  // the first is answered, the second is not
    CHECK(only(m, 31).status == Status::Attention);
    CHECK(only(m, 31).since == 10);
    CHECK(only(m, 31).asked == 20);
    m.handle(Post("c2"), 40);
    CHECK(only(m, 41).status == Status::Running);
    CHECK(only(m, 41).since == 40);
    m.handle(Ask(), 50);  // another wait
    CHECK(only(m, 51).since == 50);
    m.handle(E("Stop"), 60);
    CHECK(only(m, 61).since == 60);
}

TEST(a_request_that_is_held_back_begins_to_wait_when_it_is_shown) {
    StatusBoard m;
    m.handle(Prompt(), 5);
    m.handle(Pre("c1"), 9);
    Event ask = Ask();
    ask.quietFor = 300;
    m.handle(ask, 10);
    CHECK(only(m, 200).status == Status::Running);
    CHECK(only(m, 200).since == 5);
    CHECK(only(m, 311).status == Status::Attention);
    CHECK(only(m, 311).since == 310);
    CHECK(only(m, 311).asked == 310);
    m.handle(E("Notification", {.notice = "idle"}), 400);  // says nothing about it
    CHECK(only(m, 401).since == 310);

    // One that shows at once ends, and one that is held back is left: it waits anew once that shows.
    m.handle(Post("c1"), 500);
    m.handle(Pre("c2"), 501);
    m.handle(Ask(), 502);
    m.handle(Pre("c3", "Edit"), 503);
    Event later = E("PermissionRequest", {.tool = "Edit"});
    later.quietFor = 300;
    m.handle(later, 504);
    m.handle(Post("c2"), 600);
    CHECK(only(m, 601).status == Status::Running);
    CHECK(only(m, 601).since == 600);
    CHECK(only(m, 805).status == Status::Attention);
    CHECK(only(m, 805).since == 804);
}

TEST(a_wait_known_only_from_a_notification_has_a_beginning) {
    StatusBoard m;
    m.handle(Prompt(), 5);
    m.handle(E("Notification", {.notice = "permission_prompt"}), 10);
    CHECK(only(m, 11).status == Status::Attention);
    CHECK(only(m, 11).since == 10);
    CHECK(only(m, 11).asked == 10);
}

TEST(A_snooze_restores_only_the_same_pending_request_at_its_deadline) {
    for (const auto &[choice, seconds] : {std::pair{Reminder::FiveMinutes, 300}, std::pair{Reminder::FifteenMinutes, 900}}) {
        StatusBoard board;
        board.handle(Ask(), 1);
        const auto id = board.sessions(1).front().requests.front().serial;
        board.remind(id, choice, 10);
        const auto quiet = board.sessions(10).front();
        CHECK(quiet.status == Status::Running && quiet.requests.empty());
        CHECK(quiet.muted == std::vector<Request>{{10.0 + seconds, id, false, "Bash", 1}});
        CHECK(quiet.seen == 1);
        CHECK(board.display(10 + seconds - 0.001) == Status::Running);
        const auto again = board.sessions(10 + seconds).front();
        CHECK(again.status == Status::Attention && again.since == 10 + seconds && again.asked == again.since);
        CHECK(again.muted.empty() && again.requests == quiet.muted);
        board.remind(id, Reminder::Restore, 12 + seconds);  // old menu, already restored
        CHECK(board.sessions(12 + seconds).front().since == again.since);
    }
}

TEST(Seen_and_snoozed_requests_are_independent_even_in_the_same_tick) {
    StatusBoard board;
    board.handle(E("PermissionRequest", {.call = "one"}), 1);
    board.handle(E("Elicitation", {.call = "two"}), 1);
    const auto both = board.sessions(1).front().requests;
    REQUIRE(both.size() == 2);
    board.remind(both[0].serial, Reminder::Seen, 2);
    CHECK(board.sessions(2).front().requests == std::vector<Request>{both[1]});
    board.remind(both[1].serial, Reminder::FiveMinutes, 3);
    CHECK(board.display(3) == Status::Running);
    board.handle(E("PermissionRequest", {.call = "three"}), 4);
    const auto fresh = board.sessions(4).front();
    CHECK(fresh.status == Status::Attention && fresh.since == 4);
    REQUIRE(fresh.requests.size() == 1 && fresh.muted.size() == 2);
    board.handle(Post("one"), 5);
    board.handle(E("ElicitationResult", {.call = "two"}), 6);
    board.remind(both[0].serial, Reminder::Seen, 7);
    board.remind(both[1].serial, Reminder::Restore, 8);
    CHECK(board.sessions(8).front().requests == fresh.requests && board.sessions(8).front().muted.empty());
    board.handle(Post("three"), 9);
    CHECK(board.display(400) == Status::Running);
}

TEST(Seen_waits_can_be_restored_and_automatic_review_stays_private_until_due) {
    StatusBoard board;
    auto ask = Ask();
    ask.quietFor = 5;
    board.handle(ask, 1);
    board.remind(1, Reminder::Seen, 2);
    CHECK(board.sessions(5).front().muted.empty());
    REQUIRE(board.display(6) == Status::Attention);
    const auto id = board.sessions(6).front().requests.front().serial;
    board.remind(id, Reminder::Seen, 7);
    CHECK(board.display(4000) == Status::Running);
    board.remind(id, Reminder::Restore, 4000);
    CHECK(board.display(4000) == Status::Attention);
    CHECK(board.sessions(4000).front().requests == std::vector<Request>{{4000, id, false, "Bash", 1}});
    board.remind(id, Reminder::FiveMinutes, 4001);
    board.handle(E("Stop"), 4002);
    CHECK(board.sessions(4002).front().muted.empty());
    CHECK(board.display(4301) == Status::Idle);
}
