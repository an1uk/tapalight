// What each tool says of itself, and that nothing else speaks of any one of them.
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

#include "actions/action.h"
#include "check.h"
#include "other_tools.h"
#include "temp.h"
#include "tools/tool.h"

using namespace tl;

namespace {

std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// Without what follows a // that is not part of an address.
std::string withoutComments(const std::string &text) {
    std::string code;
    bool comment = false;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '\n') comment = false;
        else if (text.compare(i, 2, "//") == 0 && (i == 0 || text[i - 1] != ':')) comment = true;
        if (!comment) code += text[i];
    }
    return code;
}

}  // namespace

TEST(No_tool_is_named_outside_its_own_files) {
    CHECK(withoutComments("a // Claude\nb \"x://y\"") == "a \nb \"x://y\"");
    std::vector<std::string> names{"chatgpt", "anthropic", "openai"};
    for (const Tool *tool : allTools()) names.push_back(lower(std::string(tool->hook->id)));
    int files = 0;
    for (const char *folder : {"src/actions", "src/app", "src/core"}) {  // the tests run in the repository
        REQUIRE(fs::is_directory(folder));
        for (const auto &entry : fs::directory_iterator(folder)) {
            const std::string name = entry.path().filename().string();
            // The one reads the settings of 0.3.0, and the other is a picture.
            if (name == "config_0_3.cpp" || name.ends_with(".ico")) continue;
            files++;
            const std::string code = lower(withoutComments(get(entry.path())));
            for (const std::string &tool : names)
                if (code.find(tool) != std::string::npos)
                    tl::test::fail(__FILE__, __LINE__, (name + " names " + tool).c_str());
        }
    }
    CHECK(files > 40);
}

TEST(What_a_tool_says_of_its_app_can_be_used) {
    for (const Tool *tool : allTools()) {
        const auto dictates = [](const char *text) {
            const auto chord = parseChord(text);
            return chord && chordText(*chord) == text;
        };
        CHECK(!tool->terminalDictation || dictates(tool->terminalDictation));
        CHECK(!tool->modeKey || dictates(tool->modeKey));
        const AiApp *app = tool->app;
        if (!app) continue;
        CHECK(app->name && *app->name);
        for (const auto program : app->programs) CHECK(program.ends_with(L".exe") && findProgram(program));
        CHECK(!app->dictation || dictates(app->dictation));
        CHECK(!app->modeKey || dictates(app->modeKey));
        // The hook cuts any other id, and the link would then lead nowhere.
        CHECK(!app->sessionLink || tool->hook->wholeSession);
        CHECK(!app->hostLink == !tool->hook->hostVariable);
        CHECK(!tool->hook->hostVariable == tool->hook->hostPrefix.empty());
        for (const char *link : {app->waitingLink, app->newLink, app->sessionLink, app->hostLink})
            CHECK(!link || !linkScheme(link).empty());
    }
}

TEST(An_app_that_hears_only_real_keys_has_a_shortcut_that_is_held_and_the_keypad_can_send) {
    int found = 0;
    for (const Tool *tool : allTools()) {
        if (!tool->app || !tool->app->realKeyOnly) continue;
        found++;
        CHECK(tool->app->listening == Listening::Held);
        REQUIRE(tool->app->dictation);
        CHECK(keypadKey(*parseChord(tool->app->dictation), [](uint16_t key) { return simulatedScanCode(false, key); }));
    }
    CHECK(found == 1);
    CHECK(findTool("claude")->app->dictationNote ==
          std::wstring(L"In Claude, open Settings, Desktop app, Quick write and turn on \"Dictate anywhere\". Hold the "
                       L"key while you speak."));
}

TEST(Programs_are_found_by_their_name) {
    CHECK(findProgram(L"claude.exe") == findTool("claude"));
    CHECK(findProgram(L"chatgpt.exe") == findTool("codex"));
    CHECK(findProgram(L"codex.exe") == findTool("codex"));
    for (const wchar_t *other : {L"", L"claude", L"notclaude.exe", L"cmd.exe"}) CHECK(!findProgram(other));
}

TEST(Only_links_that_begin_as_a_tools_do_are_known) {
    CHECK(linkScheme("claude://code/new") == "claude");
    CHECK(linkScheme("codex://threads/x") == "codex");
    for (const char *other : {"", ":", "://", "codex", "code://x", "codexx://x", "https://example.com/", "file:///C:/x"})
        CHECK(linkScheme(other).empty());
}

TEST(A_tool_with_nothing_optional_is_never_found_by_program_or_link) {
    const HookTool hook{"bare", {}, {}};
    const Tool bare = toolWith(hook);
    const OtherTools only({&bare});
    CHECK(findTool("bare") == &bare);
    CHECK(!findTool("claude"));
    CHECK(!findProgram(L""));
    CHECK(linkScheme("claude://code/new").empty());
    for (const Action *action : allActions()) CHECK(!action->offers || !action->offers(bare));
}

TEST(Only_Claude_Code_in_a_terminal_is_known_to_switch_mode_by_a_key) {
    for (const Tool *tool : allTools()) {
        const bool claude = tool->hook->id == "claude";
        CHECK((tool->modeKey != nullptr) == claude);
        CHECK(!tool->app || !tool->app->modeKey);
    }
    const char *key = findTool("claude")->modeKey;
    CHECK(key && key == std::string("Shift+Tab"));
}
