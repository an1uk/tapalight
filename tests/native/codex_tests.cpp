// How Codex's requests for permission are shown. Codex tells hooks of a request before anyone has looked at it,
// says nothing when it is refused, and gives its sub-agents the session of the chat they work for.
#include <winsock2.h>
#include <windows.h>

#include <string>

#include "app/connections.h"
#include "app/engine.h"
#include "check.h"
#include "core/status.h"
#include "temp.h"
#include "tools/codex_review.h"
#include "tools/tool.h"

using namespace tl;

namespace {

struct Said {
    const char *call = nullptr, *agent = nullptr, *tool = "Bash", *turn = "t1", *app = "codex";
};

std::string datagram(const char *name, const Said &said = {}) {
    std::string text = std::string("{\"app\":\"") + said.app + "\",\"session_id\":\"s\",\"hook_event_name\":\"" + name +
                       "\",\"turn_id\":\"" + said.turn + "\",\"tool_name\":\"" + said.tool + "\"";
    if (said.call) text += std::string(",\"tool_use_id\":\"") + said.call + "\"";
    if (said.agent) text += std::string(",\"agent_id\":\"") + said.agent + "\"";
    return text + "}";
}

// What the app does with a datagram, but at a time of the test's choosing.
struct Chat {
    StatusBoard board{};
    const char *app = "codex";

    Status at(double now, const char *name, Said said = {}, double quietFor = 0) {
        said.app = app;
        auto event = readEvent(datagram(name, said));
        REQUIRE(event);
        event->quietFor = quietFor;
        board.handle(*event, now);
        return board.display(now);
    }
};

struct Profile {
    TempDir dir;
    fs::path hook = dir.path / L"tapalight-hook.exe";
    Connections connections{dir.path / L"data", false, [](const wchar_t *) { return std::nullopt; }, dir.path, hook};
    Profile() { put(hook, ""); }
    void config(std::string_view text) { put(dir.path / L".codex" / L"config.toml", text); }
};

}  // namespace

TEST(a_refused_codex_request_is_over_when_codex_goes_on_to_something_else) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a"});
    CHECK(chat.at(2, "PermissionRequest") == Status::Attention);
    CHECK(chat.at(30, "PreToolUse", {.call = "b"}) == Status::Running);
    // One that is never answered does not hold up the next.
    CHECK(chat.at(31, "PermissionRequest") == Status::Attention);
    CHECK(chat.at(40, "PostToolUse", {.call = "b"}) == Status::Running);
}

TEST(codex_commands_sent_together_do_not_answer_a_request) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a"});
    chat.at(2, "PermissionRequest");
    CHECK(chat.at(4, "PreToolUse", {.call = "b"}) == Status::Attention);
    CHECK(chat.at(60, "PostToolUse", {.call = "b"}) == Status::Attention);
    CHECK(chat.at(90, "PostToolUse", {.call = "a"}) == Status::Running);
}

TEST(ten_seconds_tell_commands_sent_together_from_the_next_ones) {
    for (const bool later : {false, true}) {
        Chat chat;
        chat.at(0, "UserPromptSubmit");
        chat.at(1, "PreToolUse", {.call = "a"});
        chat.at(2, "PermissionRequest");
        CHECK(chat.at(later ? 12 : 11.9, "PreToolUse", {.call = "b"}) ==
              (later ? Status::Running : Status::Attention));
    }
}

TEST(another_codex_agent_going_on_does_not_answer_a_request) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a", .agent = "A"});
    chat.at(2, "PermissionRequest", {.agent = "A"});
    CHECK(chat.at(60, "PreToolUse", {.call = "b"}) == Status::Attention);
    CHECK(chat.at(61, "PreToolUse", {.call = "c", .agent = "B"}) == Status::Attention);
    CHECK(chat.at(62, "PreToolUse", {.call = "d", .agent = "A"}) == Status::Running);
}

TEST(a_codex_request_that_no_command_answers_is_over_with_the_next_command) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a"});
    CHECK(chat.at(2, "PermissionRequest", {.tool = "NetworkAccess"}) == Status::Attention);
    chat.at(20, "PostToolUse", {.call = "a"});
    CHECK(chat.at(21, "PreToolUse", {.call = "b"}) == Status::Running);
}

TEST(a_refused_call_no_longer_counts_as_a_long_command) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a"});
    chat.at(2, "PermissionRequest");
    chat.at(30, "PreToolUse", {.call = "b"});
    chat.at(31, "PostToolUse", {.call = "b"});
    CHECK(chat.board.display(31 + 1801) == Status::Idle);
}

TEST(claude_going_on_does_not_answer_a_request) {
    Chat chat{.app = "claude"};
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a"});
    chat.at(2, "PermissionRequest");
    CHECK(chat.at(60, "PreToolUse", {.call = "b"}) == Status::Attention);
}

TEST(a_finished_subagent_asks_nothing_more) {
    for (const char *app : {"codex", "claude"}) {
        Chat chat{.app = app};
        chat.at(0, "UserPromptSubmit");
        chat.at(1, "PreToolUse", {.call = "a", .agent = "A"});
        chat.at(2, "PermissionRequest", {.agent = "A"});
        chat.at(3, "PreToolUse", {.call = "b", .agent = "B"});
        chat.at(4, "PermissionRequest", {.agent = "B"});
        CHECK(chat.at(5, "SubagentStop", {.agent = "A"}) == Status::Attention);
        CHECK(chat.at(6, "SubagentStop", {.agent = "B"}) == Status::Running);
        CHECK(chat.board.display(6 + 1801) == Status::Idle);  // nor is it in a long command
    }
}

TEST(a_subagent_finishing_does_not_end_the_chats_own_request) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PermissionRequest");
    CHECK(chat.at(2, "SubagentStop", {.agent = "A"}) == Status::Attention);
}

TEST(a_codex_subagent_stopped_or_prompted_leaves_the_chat_as_it_was) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PermissionRequest");
    CHECK(chat.at(2, "UserPromptSubmit", {.agent = "A", .turn = "tA"}) == Status::Attention);
    chat.at(3, "PermissionRequest", {.agent = "A", .turn = "tA"});
    CHECK(chat.at(4, "Interrupt", {.agent = "A", .turn = "tA"}) == Status::Attention);
    CHECK(chat.at(5, "PostToolUse", {.call = "a"}) == Status::Running);
    CHECK(chat.at(6, "Stop") == Status::Done);
}

TEST(a_subagent_working_on_after_its_chat_has_ended_leaves_it_ended) {
    const struct {
        const char *chatEnds, *agentEnds;
        Status after;
    } cases[] = {{"Stop", "SubagentStop", Status::Done}, {"Stop", "Interrupt", Status::Done},
                 {"Interrupt", "SubagentStop", Status::Idle}};
    for (const auto &c : cases) {
        Chat chat;
        chat.at(0, "UserPromptSubmit");
        chat.at(1, c.chatEnds);
        CHECK(chat.at(2, "PreToolUse", {.call = "a", .agent = "A", .turn = "tA"}) == Status::Running);
        CHECK(chat.at(3, "PermissionRequest", {.agent = "A", .turn = "tA"}) == Status::Attention);
        chat.at(4, "PreToolUse", {.call = "b", .agent = "B", .turn = "tB"});
        CHECK(chat.at(5, c.agentEnds, {.agent = "A", .turn = "tA"}) == Status::Running);  // B still works
        CHECK(chat.at(6, c.agentEnds, {.agent = "B", .turn = "tB"}) == c.after);
    }
}

TEST(a_chat_that_has_ended_stays_running_while_any_subagent_works) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "Stop");
    chat.at(2, "PreToolUse", {.call = "a", .agent = "A", .turn = "tA"});
    chat.at(3, "PreToolUse", {.call = "b", .agent = "B", .turn = "tB"});
    chat.at(4, "PostToolUse", {.call = "b", .agent = "B", .turn = "tB"});  // and thinks about what to do next
    CHECK(chat.at(5, "SubagentStop", {.agent = "A", .turn = "tA"}) == Status::Running);
    CHECK(chat.at(6, "SubagentStop", {.agent = "B", .turn = "tB"}) == Status::Done);
}

TEST(a_subagents_command_that_ends_after_its_chat_was_stopped_leaves_it_stopped) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a", .agent = "A", .turn = "tA"});
    CHECK(chat.at(2, "Interrupt") == Status::Idle);
    CHECK(chat.at(3, "PostToolUse", {.call = "a", .agent = "A", .turn = "tA"}) == Status::Running);
    CHECK(chat.at(4, "SubagentStop", {.agent = "A", .turn = "tA"}) == Status::Idle);
}

TEST(stopping_a_chat_does_not_silence_a_subagent_that_goes_on) {
    Chat chat;  // the app started while a sub-agent was at work
    chat.at(0, "PreToolUse", {.call = "a", .agent = "A", .turn = "tA"});
    chat.at(1, "PostToolUse", {.call = "a", .agent = "A", .turn = "tA"});
    chat.at(2, "PreToolUse", {.call = "r"});
    CHECK(chat.at(3, "Interrupt") == Status::Idle);
    CHECK(chat.at(4, "PostToolUse", {.call = "r"}) == Status::Idle);
    CHECK(chat.at(20, "PermissionRequest", {.agent = "A", .turn = "tA"}) == Status::Attention);
}

TEST(a_subagent_finishing_does_not_end_a_chat_that_works_again) {
    for (const char *again : {"PreToolUse", "UserPromptSubmit"}) {
        Chat chat;
        chat.at(0, "UserPromptSubmit");
        chat.at(1, "Stop");
        chat.at(2, "PreToolUse", {.call = "a", .agent = "A", .turn = "tA"});
        chat.at(3, again, {.call = "r", .turn = "t2"});
        chat.at(4, "PostToolUse", {.call = "r", .turn = "t2"});
        CHECK(chat.at(5, "SubagentStop", {.agent = "A", .turn = "tA"}) == Status::Running);
    }
    Chat midway;  // the app started while the chat was at work
    midway.at(0, "PreToolUse", {.call = "a", .agent = "A", .turn = "tA"});
    CHECK(midway.at(1, "SubagentStop", {.agent = "A", .turn = "tA"}) == Status::Running);
}

TEST(a_request_that_something_else_is_answering_shows_only_if_it_lasts) {
    Chat chat;
    chat.at(0, "UserPromptSubmit");
    chat.at(1, "PreToolUse", {.call = "a"});
    CHECK(chat.at(2, "PermissionRequest", {}, 300) == Status::Running);
    CHECK(chat.board.display(301) == Status::Running);
    CHECK(chat.board.sessions(301).front().status == Status::Running);
    CHECK(chat.board.display(302) == Status::Attention);
    CHECK(chat.board.sessions(302).front().status == Status::Attention);
    CHECK(chat.at(303, "PostToolUse", {.call = "a"}) == Status::Running);

    // Answered in time it never shows, and one for the user shows at once beside it.
    chat.at(400, "PreToolUse", {.call = "b"});
    chat.at(401, "PermissionRequest", {}, 300);
    CHECK(chat.at(402, "PermissionRequest", {.agent = "A"}) == Status::Attention);
    CHECK(chat.at(403, "SubagentStop", {.agent = "A"}) == Status::Running);
    chat.at(404, "PostToolUse", {.call = "b"});
    CHECK(chat.board.display(800) == Status::Running);
}

TEST(codex_reviews_its_own_requests_only_where_its_settings_plainly_say_so) {
    using codex::reviewsItself;
    CHECK(reviewsItself("approvals_reviewer = \"auto_review\"\n"));
    CHECK(reviewsItself("model = \"x\"\r\napproval_policy = \"on-request\"\r\n  approvals_reviewer='auto_review' # me\r\n"));
    CHECK(reviewsItself("approvals_reviewer = \"guardian_subagent\""));  // its older name
    CHECK(!reviewsItself(""));
    CHECK(!reviewsItself("approvals_reviewer = \"user\""));
    CHECK(!reviewsItself("# approvals_reviewer = \"auto_review\""));
    CHECK(!reviewsItself("approvals_reviewer_2 = \"auto_review\""));
    CHECK(!reviewsItself("approvals_reviewer = \"auto_review"));
    CHECK(!reviewsItself("approvals_reviewer = auto_review"));
    CHECK(!reviewsItself("approvals_reviewer"));
    CHECK(!reviewsItself("[profiles.other]\napprovals_reviewer = \"auto_review\""));
    // Another policy may ask the user, and a profile may say otherwise.
    CHECK(!reviewsItself("approval_policy = \"untrusted\"\napprovals_reviewer = \"auto_review\""));
    CHECK(!reviewsItself("approvals_reviewer = \"auto_review\"\napproval_policy = { granular = {} }"));
    CHECK(!reviewsItself("profile = \"work\"\napprovals_reviewer = \"auto_review\""));
    const std::string yes = "approvals_reviewer = \"auto_review\"\n";
    CHECK(reviewsItself("\xEF\xBB\xBF" + yes));
    CHECK(reviewsItself(yes + "approval_policy = \"on-failure\""));  // read by Codex as on-request
    CHECK(!reviewsItself("approvals_reviewer = \"auto_review\" x"));
    // The same said in TOML's other ways.
    CHECK(!reviewsItself(yes + "approval_policy.granular.rules = true"));
    CHECK(!reviewsItself(yes + "[approval_policy.granular]\nrules = true"));
    CHECK(!reviewsItself(yes + "[tools]\nx = 1\n[approval_policy.granular]\nrules = true"));
    CHECK(!reviewsItself(yes + "\"approval_policy\" = \"untrusted\""));
    CHECK(!reviewsItself(yes + "'profile' = \"work\""));
    // What stands in a text of several lines is no setting.
    CHECK(!reviewsItself("notes = \"\"\"\n" + yes + "\"\"\"\n"));
    CHECK(!reviewsItself(yes + "notes = '''\n[x]\n'''\napproval_policy = \"untrusted\""));
    CHECK(reviewsItself("notes = \"\"\"\n[x]\n\"\"\"\n" + yes));
    CHECK(reviewsItself("notes = \"\"\"one line\"\"\"\n" + yes));
    CHECK(!reviewsItself("x = \"\"\"a \\\"\"\"\n" + yes + "\"\"\"\n"));
    CHECK(!reviewsItself("x = [\"\"\"\n" + yes + "\"\"\"]\n"));
    CHECK(!reviewsItself("x = { a = '''\n" + yes + "''' }\n"));
    CHECK(!reviewsItself(yes + "approval_policy = \"\"\"never\"\"\"\n"));
    CHECK(!reviewsItself(yes + "profile = '''work'''\n"));
    CHECK(!reviewsItself(yes + "x = \"\"\"never closed\n"));
    // Nor does a list of several lines hide what comes after it.
    const std::string list = "x = [  # a ] in a comment\n  [\"]\", ']'],\n  [2],\n]\n";
    CHECK(reviewsItself(list + yes));
    CHECK(!reviewsItself(yes + list + "profile = \"work\"\n"));
    CHECK(!reviewsItself(yes + "x = [\n1,\n"));
    // Names that would have to be decoded, and the settings as tables.
    CHECK(!reviewsItself(yes + "\"pro\\u0066ile\" = \"work\""));
    CHECK(!reviewsItself(yes + "[\"approval\\u005fpolicy\".granular]"));
    CHECK(!reviewsItself(yes + "[[approval_policy]]"));
    CHECK(!reviewsItself(yes + "[ profile ]"));
    CHECK(reviewsItself(yes + "[projects.'c:\\x']\ntrust_level = \"trusted\"\n[profiles.work]\n"));
}

TEST(the_settings_beside_connected_hooks_say_who_answers) {
    Profile p;
    const Tool &codex = *findTool("codex"), &claude = *findTool("claude");
    CHECK(!p.connections.reviewsItself(codex));
    p.connections.connect(codex);
    CHECK(!p.connections.reviewsItself(codex));  // no config.toml
    p.config("approvals_reviewer = \"auto_review\"\n");
    CHECK(p.connections.reviewsItself(codex));
    CHECK(!p.connections.reviewsItself(claude));
    p.config("approvals_reviewer = \"user\"\n");  // changed while the app runs
    CHECK(!p.connections.reviewsItself(codex));
    p.config("approvals_reviewer = \"auto_review\"\n");
    p.connections.disconnect(codex);
    CHECK(!p.connections.reviewsItself(codex));
}
