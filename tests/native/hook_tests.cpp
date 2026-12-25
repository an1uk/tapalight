// HookProgramTests of 0.1.0, ported one for one, and what the native version adds. The built
// tapalight-hook.exe is run with TAPALIGHT_PORT naming a socket of the test's own.
#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>

#include "check.h"
#include "core/json.h"
#include "core/status.h"
#include "core/text.h"
#include "hook/message.h"
#include "recorder.h"
#include "tools/list.h"
#include "tools/tool.h"

using namespace tl;

namespace {

constexpr const wchar_t *kHost = L"CLAUDE_CODE_HOST_SESSION_ID";

// A UDP socket on a free loopback port, which TAPALIGHT_PORT names while this lives.
struct Listener {
    SOCKET socket_ = INVALID_SOCKET;
    wchar_t before[16] = {}, hostBefore[128] = {};
    DWORD had = 0, hadHost = 0;

    Listener() {
        WSADATA wsa;
        REQUIRE(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
        socket_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        REQUIRE(socket_ != INVALID_SOCKET);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // port 0: any free one
        int length = sizeof address;
        REQUIRE(bind(socket_, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0);
        REQUIRE(getsockname(socket_, reinterpret_cast<sockaddr *>(&address), &length) == 0);
        had = GetEnvironmentVariableW(L"TAPALIGHT_PORT", before, 16);
        // Without this the hook would send to the port of the owner's running app.
        REQUIRE(SetEnvironmentVariableW(L"TAPALIGHT_PORT", std::to_wstring(ntohs(address.sin_port)).c_str()));
        // Set if the tests are run from a chat in Claude's app, whose id the hook would pass on.
        hadHost = GetEnvironmentVariableW(kHost, hostBefore, 128);
        SetEnvironmentVariableW(kHost, nullptr);
    }
    ~Listener() {
        SetEnvironmentVariableW(kHost, hadHost > 0 && hadHost < 128 ? hostBefore : nullptr);
        SetEnvironmentVariableW(L"TAPALIGHT_PORT", had > 0 && had < 16 ? before : nullptr);
        closesocket(socket_);
        WSACleanup();
    }

    std::optional<std::string> receive() {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(socket_, &ready);
        timeval wait{0, 300000};
        if (select(0, &ready, nullptr, nullptr, &wait) != 1) return std::nullopt;
        std::string data(65536, '\0');
        const int got = recv(socket_, data.data(), static_cast<int>(data.size()), 0);
        REQUIRE(got >= 0);
        data.resize(static_cast<size_t>(got));
        return data;
    }
};

struct Result {
    DWORD exit = 1;
    std::string output;  // standard output and error together
};

// Runs the built hook with the arguments, the text on its standard input.
Result runHook(std::wstring_view arguments, std::string_view input) {
    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(nullptr, path, 32768);
    REQUIRE(length > 0 && length < 32768);
    std::wstring line(path, length);
    line = L"\"" + line.substr(0, line.find_last_of(L'\\')) + L"\\tapalight-hook.exe\"";
    if (!arguments.empty()) line.append(L" ").append(arguments);

    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE inRead = nullptr, inWrite = nullptr, outRead = nullptr, outWrite = nullptr;
    REQUIRE(CreatePipe(&inRead, &inWrite, &inherit, 0));
    REQUIRE(CreatePipe(&outRead, &outWrite, &inherit, 0));
    SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW start{};
    start.cb = sizeof start;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = inRead;
    start.hStdOutput = outWrite;
    start.hStdError = outWrite;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                        nullptr, &start, &process);
    CloseHandle(inRead);
    CloseHandle(outWrite);
    DWORD written = 0;
    if (started) WriteFile(inWrite, input.data(), static_cast<DWORD>(input.size()), &written, nullptr);
    CloseHandle(inWrite);

    Result result;
    char buffer[4096];
    DWORD n = 0;
    while (ReadFile(outRead, buffer, sizeof buffer, &n, nullptr) && n > 0) result.output.append(buffer, n);
    CloseHandle(outRead);
    REQUIRE(started);
    REQUIRE(WaitForSingleObject(process.hProcess, 20000) == WAIT_OBJECT_0);
    GetExitCodeProcess(process.hProcess, &result.exit);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    CHECK(written == input.size());  // the tool must never meet a broken pipe
    return result;
}

// What one quiet, successful run sends.
std::optional<std::string> sentBy(std::string_view input, std::wstring_view arguments = L"claude") {
    Listener listener;
    const Result result = runHook(arguments, input);
    CHECK(result.exit == 0);
    CHECK(result.output.empty());
    return listener.receive();
}

Json parsed(const std::optional<std::string> &message) {
    REQUIRE(message);
    auto json = parseJson(*message);
    REQUIRE(json);
    return std::move(*json);
}

std::string textAt(Json &object, std::string_view name) {
    const Json *value = object.find(name);
    REQUIRE(value && value->kind == Json::Kind::String);
    return value->text;
}

// The member of a message that is still a temporary.
std::string textIn(Json object, std::string_view name) { return textAt(object, name); }

void garbage(std::string_view input) { CHECK(!sentBy(input)); }

}  // namespace

TEST(Sends_only_allowed_fields_with_the_last_eight_of_each_id) {
    const auto sent = sentBy(R"({"hook_event_name":"PreToolUse","session_id":"0123456789abcdef","tool_use_id":"toolu_AAAABBBBCCCC","tool_name":"Bash",
 "cwd":"C:\\SECRET\\shop","prompt":"SECRET","tool_input":{"command":"SECRET","session_id":"SECRET"},
 "background_tasks":[{"type":"subagent","command":"SECRET"}],"source":"has spaces SECRET"})");
    Json root = parsed(sent);
    CHECK(sent->find("SECRET") == std::string::npos);
    CHECK(textAt(root, "app") == "claude");
    CHECK(textAt(root, "session_id") == "89abcdef");
    CHECK(textAt(root, "tool_use_id") == "BBBBCCCC");
    CHECK(textAt(root, "tool_name") == "Bash");
    CHECK(textAt(root, "folder") == "shop");
    const Json *tasks = root.find("background_tasks");
    REQUIRE(tasks && tasks->kind == Json::Kind::Array && tasks->items.size() == 1);
    CHECK(tasks->items[0].text == "subagent");
    CHECK(!root.find("source"));
}

TEST(Forwards_a_very_large_payload) {
    const auto sent = sentBy("{\"tool_response\":\"" + std::string(5'000'000, 'x') +
                                 "\",\"hook_event_name\":\"PostToolUse\",\"session_id\":\"s\"}",
                             L"codex");
    REQUIRE(sent);
    CHECK(sent->find("\"PostToolUse\"") != std::string::npos);
    CHECK(sent->find("\"codex\"") != std::string::npos);
}

TEST(Lookalike_text_inside_strings_and_nested_objects_is_not_read) {
    Json root = parsed(sentBy(R"({"note":"\"session_id\":\"fake\" } ]","tool_input":{"hook_event_name":"Fake","a":[1,{"b":"}"}]},
 "n":-1.5e3,"t":true,"z":null,"hook_event_name":"Stop","session_id":"real"})"));
    CHECK(textAt(root, "hook_event_name") == "Stop");
    CHECK(textAt(root, "session_id") == "real");
}

TEST(Garbage_exits_zero_and_says_nothing_unclosed) { garbage(R"({"hook_event_name":"Stop","session_id":"s")"); }
TEST(Garbage_exits_zero_and_says_nothing_trailing) { garbage(R"({"hook_event_name":"Stop"} trailing)"); }
TEST(Garbage_exits_zero_and_says_nothing_empty) { garbage(""); }
TEST(Garbage_exits_zero_and_says_nothing_not_json) { garbage("not json"); }
TEST(Garbage_exits_zero_and_says_nothing_array) { garbage("[1,2]"); }

TEST(hook_survives_hostile_input) {
    using namespace std::string_literals;
    garbage(R"({"session_id":"\)");
    garbage("{\"session_id\":\"s\"}\0"s);
    garbage("\xFF\xFE{\0}\0"s);
    garbage("{\"a\":" + std::string(1'000'000, '['));
    garbage("{\"background_tasks\":[" + std::string(1'000'000, '{'));
    CHECK(sentBy("\xEF\xBB\xBF{\"hook_event_name\":\"Stop\"}"));
}

TEST(hook_with_an_overlong_port_is_quiet) {
    Listener listener;
    REQUIRE(SetEnvironmentVariableW(L"TAPALIGHT_PORT", L"999999999999"));
    const Result result = runHook(L"claude", R"({"hook_event_name":"Stop","session_id":"s"})");
    CHECK(result.exit == 0);
    CHECK(result.output.empty());
}

TEST(unknown_or_missing_argument_is_claude) {
    for (const wchar_t *arguments : {L"", L"claude", L"gemini", L"CODEX", L"codex extra", L"\"\""})
        CHECK(textIn(parsed(sentBy(R"({"hook_event_name":"Stop","session_id":"s"})", arguments)), "app") == "claude");
}

TEST(hook_takes_every_listed_tool_as_its_argument) {
    for (const HookTool &tool : kHookTools)
        CHECK(textIn(parsed(sentBy(R"({"hook_event_name":"Stop","session_id":"s"})", wide(tool.id))), "app") == tool.id);
}

TEST(an_ordinary_run_never_forwards_prompt_command_path_or_reply) {
    for (const HookTool &tool : kHookTools) {
        const auto sent = sentBy(R"({"hook_event_name":"Stop","session_id":"0123456789abcdef","turn_id":"turn-1",
 "prompt":"SECRETPROMPT","command":"SECRETCOMMAND","cwd":"C:\\SECRETPATH\\shop","transcript_path":"SECRETPATH",
 "agent_transcript_path":"SECRETPATH","tool_input":{"command":"SECRETCOMMAND","file_path":"SECRETPATH"},
 "tool_response":"SECRETREPLY","last_assistant_message":"SECRETREPLY","message":"SECRETREPLY",
 "stop_hook_active":false,"background_tasks":[{"type":"shell","command":"SECRETCOMMAND","description":"SECRETPROMPT"}]})",
                                 wide(tool.id));
        Json root = parsed(sent);
        CHECK(sent->find("SECRET") == std::string::npos);
        CHECK(root.members.size() == 6);  // app, folder, hook_event_name, session_id, turn_id, background_tasks
    }
}

TEST(only_the_last_part_of_the_folder_is_passed_on) {
    using hook::folderOf;
    CHECK(folderOf(R"(C:\\work\\my shop)") == "my shop");
    CHECK(folderOf(R"(C:\\work\\shop\\)") == "shop");
    CHECK(folderOf("/home/me/shop/") == "shop");
    CHECK(folderOf(R"(C:\\work\/shop)") == "shop");
    CHECK(folderOf(R"(\\\\server\\share)") == "share");
    CHECK(folderOf("C:\\\\work\\\\Stra\xC3\x9F" "e") == "Stra\xC3\x9F" "e");
    CHECK(folderOf("C:\\\\\xF0\x9F\x9A\x80") == "\xF0\x9F\x9A\x80");
    for (const char *none : {"", R"(C:\\)", "C:", "/", R"(\\)", R"(C:\\a\\b\u0041)", R"(C:\\a\\b\n)", R"(C:\\a\\b\")",
                             "C:\\\\a\\\\b\x7F", "C:\\\\a\\\\b\x01"})
        CHECK(folderOf(none).empty());
    // What is no valid UTF-8 would make the app drop the whole message: cut short, too long a form, half a pair,
    // beyond the last character, a lone second byte.
    for (const char *bad : {"\xC3", "a\xC3z", "\xE2\x82", "\xC0\xAF", "\xE0\x80\xAF", "\xED\xA0\x80",
                            "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\x80", "\xFF"})
        CHECK(folderOf("C:\\\\a\\\\" + std::string(bad)).empty());
    CHECK(folderOf("C:\\\\" + std::string(255, 'a')).size() == 255);
    CHECK(folderOf("C:\\\\" + std::string(256, 'a')).empty());
    // Something odd higher up in the path does no harm.
    CHECK(folderOf("C:\\\\\xFF\\\\\\u0041\\\\shop") == "shop");
}

TEST(only_a_cwd_that_is_text_at_the_top_names_the_folder) {
    const auto said = [](std::string_view input) { return hook::message(input, claude::hook); };
    CHECK(said(R"({"session_id":"s","cwd":7})") == R"({"app":"claude","session_id":"s"})");
    CHECK(said(R"({"session_id":"s","tool_input":{"cwd":"C:\\x"}})") == R"({"app":"claude","session_id":"s"})");
    CHECK(said(R"({"session_id":"s","cwd":"C:\\x","cwd":"C:\\"})") == R"({"app":"claude","session_id":"s"})");
    const auto event = parseEvent(said("{\"hook_event_name\":\"Stop\",\"session_id\":\"s\",\"cwd\":\"C:\\\\\xC3\xA9 a\"}"));
    CHECK(event.has_value());
}

TEST(the_host_id_is_passed_on_only_if_it_looks_like_one) {
    constexpr std::string_view in = R"({"hook_event_name":"Stop","session_id":"s"})";
    const auto said = [&](std::string_view host) { return hook::message(in, claude::hook, host); };
    CHECK(said("local_09c7-A1") ==
          R"({"app":"claude","hook_event_name":"Stop","host":"local_09c7-A1","session_id":"s"})");
    CHECK(said("local_" + std::string(64, 'a')).find("host") != std::string::npos);
    for (const auto &bad : {std::string(), std::string("09c7"), std::string("local_"), std::string("local_a\"b"),
                            std::string("local_a_b"), std::string("local_a b"), "local_" + std::string(65, 'a')})
        CHECK(said(bad) == R"({"app":"claude","hook_event_name":"Stop","session_id":"s"})");
    CHECK(hook::message(in, codex::hook, "local_09c7").find("host") == std::string::npos);
}

TEST(the_built_hook_reads_the_host_id_from_its_variable) {
    constexpr std::string_view input = R"({"hook_event_name":"Stop","session_id":"s"})";
    const auto sentWith = [&](const wchar_t *host, const wchar_t *tool) {
        Listener listener;
        REQUIRE(SetEnvironmentVariableW(kHost, host));
        CHECK(runHook(tool, input).exit == 0);
        return parsed(listener.receive());
    };
    CHECK(textIn(sentWith(L"local_test-1", L"claude"), "host") == "local_test-1");
    CHECK(!sentWith(L"local_test-1", L"codex").find("host"));
    CHECK(!sentWith(L"local_t\u00E9st", L"claude").find("host"));
    CHECK(!sentWith((L"local_" + std::wstring(500, L'a')).c_str(), L"claude").find("host"));
}

TEST(hook_forwards_a_tools_extra_names_and_ids) {
    static constexpr std::string_view names[] = {"model"}, ids[] = {"thread_id"};
    constexpr HookTool tool{"other", names, ids};
    constexpr std::string_view input =
        R"({"model":"m-1","thread_id":"0123456789abcdef","prompt":"SECRET","session_id":"s"})";
    CHECK(hook::message(input, tool) ==
          R"({"app":"other","model":"m-1","session_id":"s","thread_id":"89abcdef"})");
    CHECK(hook::message(input, kHookTools[0]) == R"({"app":"claude","session_id":"s"})");
    // Extras obey the same rule as every other value.
    CHECK(hook::message(R"({"model":"two words","thread_id":{"a":1}})", tool) == R"({"app":"other"})");
}

TEST(a_codex_session_is_sent_whole_so_that_its_link_finds_it) {
    const std::string id = "0199a213-81c0-7800-8aa1-bbab2a035a53";
    const std::string input = R"({"hook_event_name":"PermissionRequest","tool_name":"Bash","turn_id":"0123456789abcdef","session_id":")" +
                              id + "\"}";
    const auto sent = sentBy(input, L"codex");
    Json root = parsed(sent);
    CHECK(textAt(root, "session_id") == id);
    CHECK(textAt(root, "turn_id") == "89abcdef");
    CHECK(textIn(parsed(sentBy(input)), "session_id") == "2a035a53");  // Claude has no such link

    const auto event = readEvent(*sent);
    REQUIRE(event);
    StatusBoard board;
    board.handle(*event, 1);
    Recorder world;
    world.all = board.sessions(1);
    Memory memory;
    findAction("ai-attention", Kind::Key).press({world, {}, {}, false, 1, memory});
    CHECK(world.take() == Log{"link codex://threads/" + id});
}

// What fuzz/fuzz_parsers.cpp asks of every input, asked here of a few: the fuzzer runs only on GitHub.
TEST(whatever_it_is_given_the_hook_says_nothing_or_one_plain_object) {
    const std::string inputs[] = {
        "",
        "{}",
        "[1,2]",
        R"({"hook_event_name":"Stop","session_id":"s"})",
        R"({"hook_event_name":"Stop"})",
        R"({"session_id":"0123456789abcdef","session_id":"again","turn_id":"t","tool_use_id":"u","agent_id":"a"})",
        R"({"hook_event_name":"has \" quote","session_id":"sp ace","tool_name":"new\nline","source":""})",
        R"({"background_tasks":[{},{},{"type":"shell"},{"type":"two words"},7,"x"],"hook_event_name":"Stop"})",
        R"({"hook_event_name":"Stop","session_id":"s"} trailing)",
        R"({"hook_event_name":"Stop","session_id":"s","cwd":"C:\\a, {b} [c]\\it's: 100% \\"})",
        "{\"cwd\":\"/\xC3\xA9\xC3\"}",
    };
    int said = 0, events = 0;
    for (const HookTool &tool : kHookTools)
        for (const std::string &input : inputs) {
            const std::string out = hook::message(input, tool, "local_1");
            if (out.empty()) continue;
            ++said;
            CHECK(out.size() <= 4 * input.size() + 400);  // an empty task of two bytes becomes "unknown"
            // The folder's name may hold nearly anything; all else is plain. It is cut out of what was sent.
            std::string plain = out;
            if (const size_t at = out.find(R"(,"folder":")"); at != std::string::npos) {
                const size_t from = at + 11, end = out.find('"', from);
                REQUIRE(end != std::string::npos && end > from);
                CHECK(out.substr(from, end - from).find_first_of("/\\") == std::string::npos);
                plain.erase(at, end + 1 - at);
            }
            CHECK(std::ranges::all_of(plain, [](char c) {
                return isalnum(static_cast<unsigned char>(c)) ||
                       std::string_view("_.:-\"{}[],").find(c) != std::string_view::npos;
            }));
            auto json = parseJson(out);
            REQUIRE(json && json->kind == Json::Kind::Object);
            const auto event = parseEvent(out);
            CHECK(event.has_value() == (json->find("hook_event_name") && json->find("session_id")));
            CHECK(!event || event->tool == tool.id);
            events += event.has_value();
        }
    CHECK(said == 16);   // all but the first, the third and the ninth, for each of the two tools
    CHECK(events == 4);  // of which only the fourth and the tenth are events
}

TEST(a_field_that_only_another_program_writes_silences_the_hook) {
    static constexpr std::string_view marks[] = {"made_by"};
    constexpr HookTool tool{"other", {}, {}, false, marks};
    constexpr std::string_view passed = R"({"app":"other","hook_event_name":"Stop","session_id":"s"})";
    CHECK(hook::message(R"({"hook_event_name":"Stop","session_id":"s"})", tool) == passed);
    // Whatever the mark holds, and wherever it stands.
    CHECK(hook::message(R"({"hook_event_name":"Stop","session_id":"s","made_by":"1.2"})", tool).empty());
    CHECK(hook::message(R"({"made_by":null,"hook_event_name":"Stop","session_id":"s"})", tool).empty());
    CHECK(hook::message(R"({"hook_event_name":"Stop","made_by":{"a":[1]},"session_id":"s"})", tool).empty());
    // Only at the top: deeper down the same name is the user's own text.
    CHECK(hook::message(R"({"hook_event_name":"Stop","session_id":"s","tool_input":{"made_by":"x"}})", tool) ==
          passed);
    // It is that tool's mark and nobody else's.
    CHECK(hook::message(R"({"hook_event_name":"Stop","session_id":"s","made_by":"1.2"})", codex::hook) ==
          R"({"app":"codex","hook_event_name":"Stop","session_id":"s"})");
}

TEST(cursor_running_claudes_hooks_does_not_speak_as_claude) {
    // Fields from its documentation, read on 2026-12-24. It now calls the app Grok Build.
    constexpr std::string_view theirs =
        R"({"conversation_id":"c0ffee00-1111-2222-3333-444455556666","generation_id":"g-1","model":"m",)"
        R"("session_id":"c0ffee00-1111-2222-3333-444455556666","hook_event_name":"preToolUse",)"
        R"("cursor_version":"3.25.9","workspace_roots":["C:\\w"],"user_email":null,"tool_name":"Read"})";
    CHECK(hook::message(theirs, claude::hook).empty());
    CHECK(!hook::message(theirs, codex::hook).empty());  // it is Claude's mark only
    CHECK(!sentBy(theirs));                              // and the built hook sends nothing
    // Claude Code's own input is still passed on, with that name deeper down or not.
    constexpr std::string_view ours =
        R"({"session_id":"abc123","cwd":"C:\\p","hook_event_name":"PreToolUse","tool_name":"Bash",)"
        R"("tool_input":{"command":"npm test","cursor_version":"x"},"tool_use_id":"toolu_01ABC123"})";
    CHECK(hook::message(ours, claude::hook) ==
          R"({"app":"claude","folder":"p","hook_event_name":"PreToolUse","session_id":"abc123","tool_name":"Bash",)"
          R"("tool_use_id":"01ABC123"})");
    CHECK(sentBy(ours).has_value());
}
