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
