// The names that keep a test copy apart from the installed app, and the quit pipe.
#include <windows.h>

#include <atomic>
#include <string>

#include "app/control.h"
#include "check.h"

using namespace tl;

TEST(a_test_copy_has_names_of_its_own) {
    CHECK(instanceSuffix({}).empty());
    CHECK(mutexName(L"") == L"Local\\Tapalight");
    CHECK(pipeName(L"").starts_with(L"\\\\.\\pipe\\Tapalight-"));
    const std::wstring one = instanceSuffix(L"C:\\test\\one");
    CHECK(!one.empty());
    CHECK(one != instanceSuffix(L"C:\\test\\two"));
    CHECK(one == instanceSuffix(L"c:\\TEST\\One\\"));  // the same folder, spelt differently
    CHECK(mutexName(one) != mutexName(L""));
    CHECK(pipeName(one) == pipeName(L"") + one);
}

TEST(the_pipe_answers_one_command_after_another) {
    const std::wstring pipe = pipeName(L"-unit-test-" + std::to_wstring(GetCurrentProcessId()));
    CHECK(!sendControl(pipe, "quit").has_value());  // nothing is serving yet
    static std::atomic<int> replies;
    serveControl(
        pipe, [](const std::string &command) { return "got " + command; }, [](const std::string &) { ++replies; });
    for (const char *command : {"quit", "again"}) {
        std::optional<std::string> answer;
        for (int i = 0; i < 100 && !answer; i++) {
            answer = sendControl(pipe, command);
            if (!answer) Sleep(20);
        }
        CHECK(answer == "got " + std::string(command));
    }
    for (int i = 0; i < 100 && replies < 2; i++) Sleep(20);
    CHECK(replies == 2);
}

namespace {

HANDLE connectTo(const std::wstring &pipe) {
    for (int i = 0; i < 200; i++) {
        const HANDLE client = CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (client != INVALID_HANDLE_VALUE) return client;
        Sleep(20);
    }
    return INVALID_HANDLE_VALUE;
}

std::optional<std::string> ask(const std::wstring &pipe, const std::string &command) {
    std::optional<std::string> answer;
    for (int i = 0; i < 100 && !answer; i++) {
        answer = sendControl(pipe, command);
        if (!answer) Sleep(20);
    }
    return answer;
}

}  // namespace

TEST(an_asker_that_never_reads_does_not_stop_the_pipe) {
    const std::wstring pipe = pipeName(L"-unit-deaf-" + std::to_wstring(GetCurrentProcessId()));
    static std::atomic<int> replies;
    serveControl(
        pipe, [](const std::string &command) { return "got " + command; }, [](const std::string &) { ++replies; });
    const HANDLE deaf = connectTo(pipe);
    REQUIRE(deaf != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    REQUIRE(WriteFile(deaf, "quit\r\n", 6, &written, nullptr));
    for (int i = 0; i < 200 && replies < 1; i++) Sleep(20);  // 4 s
    CHECK(replies == 1);
    CHECK(ask(pipe, "next") == "got next");  // while the deaf one still holds its end
    CloseHandle(deaf);
}

TEST(a_line_that_never_ends_is_dropped_at_the_limit) {
    const std::wstring pipe = pipeName(L"-unit-flood-" + std::to_wstring(GetCurrentProcessId()));
    serveControl(pipe, [](const std::string &command) { return command; }, [](const std::string &) {});
    const HANDLE client = connectTo(pipe);
    REQUIRE(client != INVALID_HANDLE_VALUE);
    const std::string flood(250, '\r');  // carriage returns count like any other byte
    DWORD written = 0;
    REQUIRE(WriteFile(client, flood.data(), static_cast<DWORD>(flood.size()), &written, nullptr));
    bool dropped = false;
    for (int i = 0; i < 100 && !dropped; i++) {  // 2 s, well before the time limit of a silent client
        dropped = !PeekNamedPipe(client, nullptr, 0, nullptr, nullptr, nullptr);
        if (!dropped) Sleep(20);
    }
    CHECK(dropped);
    CloseHandle(client);
}
