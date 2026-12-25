// Twenty tools in place of the real list in src/tools/all.cpp, to see that the window and the actions bear them.
// build.ps1 makes build\Tapalight-many.exe with it, for tests\e2e.py only. All but the two real ones are invented.
// Their settings files are in the folder TAPALIGHT_MANY names, and never in that of a real tool.
#include <algorithm>
#include <array>
#include <iterator>

#include "core/text.h"
#include "tools/tool.h"

namespace tl {

namespace claude { extern const Tool tool; }
namespace codex { extern const Tool tool; }

namespace {

constexpr std::string_view kEvents[] = {"UserPromptSubmit", "Stop"};

Json entry(const std::wstring &hookExe, std::string_view) {
    Json hook;
    hook.kind = Json::Kind::Object;
    hook.members = {{"type", jsonString("command")}, {"command", jsonString(utf8(hookExe))}};
    return hook;
}

constexpr std::wstring_view kAspen[] = {L"aspen.exe"}, kDogwood[] = {L"dogwood.exe"}, kElder[] = {L"elder.exe"},
                            kStudio[] = {L"studio.exe"}, kIvy[] = {L"ivy.exe"}, kKauri[] = {L"kauri.exe"},
                            kLarch[] = {L"larch.exe"}, kRowan[] = {L"rowan.exe", L"rowan-beta.exe"};

constexpr AiApp kAspenApp{.name = L"Aspen", .programs = kAspen, .startId = L"Aspen", .dictation = "Ctrl+F9",
                          .dictationNote = L"Turn on dictation in Aspen.", .waitingLink = "aspen://waiting",
                          .newLink = "aspen://new"};
constexpr AiApp kDogwoodApp{.name = L"Dogwood Assistant for Very Large Projects", .programs = kDogwood,
                            .dictation = "Ctrl+Alt+Shift+F12", .listening = Listening::Tapped,
                            .dictationNote = L"Dogwood listens only once a project is open, the microphone has been "
                                             L"allowed for it in Windows, and its own voice settings are complete.",
                            .newLink = "dogwood://new"};
constexpr AiApp kElderApp{.name = L"Elder", .programs = kElder};
// Two tools that live in one program.
constexpr AiApp kStudioApp{.name = L"Studio", .programs = kStudio, .dictation = "F8", .newLink = "studio://new"};
constexpr AiApp kIvyApp{.name = L"Ivy", .programs = kIvy, .newLink = "ivy://new"};
constexpr AiApp kKauriApp{.name = L"Kauri", .programs = kKauri, .dictation = "Ctrl+Space"};
constexpr AiApp kLarchApp{.name = L"Larch", .programs = kLarch, .startId = L"Larch"};
constexpr AiApp kRowanApp{.name = L"Rowan", .programs = kRowan, .dictation = "F7", .newLink = "rowan://new"};

struct Invented {
    HookTool hook;
    const wchar_t *name, *file;
    const AiApp *app = nullptr;
    const char *terminalDictation = nullptr;
    const wchar_t *cannotReport = L"";
};

constexpr Invented kInvented[] = {
    {{"rowan", {}, {}}, L"Rowan", L"rowan.json", &kRowanApp, "Ctrl+R"},
    {{"aspen", {}, {}}, L"Aspen", L"aspen.json", &kAspenApp, "Ctrl+Space"},
    {{"birch", {}, {}}, L"Birch CLI", L"birch.json"},
    {{"cedar", {}, {}}, L"Cedar Code", L"cedar.json", nullptr, "Ctrl+Space"},
    {{"dogwood", {}, {}}, L"Dogwood Assistant for Very Large Projects", L"dogwood.json", &kDogwoodApp, nullptr,
     L"Needs you"},
    {{"elder", {}, {}}, L"Elder", L"elder.json", &kElderApp},
    {{"fir", {}, {}}, L"Fir", L"fir.json", nullptr, nullptr, L"Failed"},
    {{"gorse", {}, {}}, L"Gorse for Studio", L"gorse.json", &kStudioApp},
    {{"hazel", {}, {}}, L"Hazel for Studio", L"hazel.json", &kStudioApp},
    {{"ivy", {}, {}}, L"Ivy Agent", L"ivy.json", &kIvyApp},
    {{"juniper", {}, {}}, L"Juniper", L"juniper.json"},
    {{"kauri", {}, {}}, L"Kauri", L"kauri.json", &kKauriApp},
    {{"larch", {}, {}}, L"Larch Pair Programmer", L"larch.json", &kLarchApp, nullptr, L"Failed"},
    {{"maple", {}, {}}, L"Maple", L"maple.json"},
    {{"nutmeg", {}, {}}, L"Nutmeg", L"nutmeg.json", nullptr, "Space"},
    {{"oak", {}, {}}, L"Oak", L"oak.json"},
    {{"pine", {}, {}}, L"Pine", L"pine.json", nullptr, nullptr, L"Finished\", nor \"Failed"},
    {{"quince", {}, {}}, L"Quince", L"quince.json"},
};

Tool made(const Invented &from) {
    return {.hook = &from.hook, .name = from.name, .storageKey = from.hook.id, .variable = L"TAPALIGHT_MANY",
            .folder = L".tapalight-many", .file = from.file, .events = kEvents, .entry = entry,
            .translate = [](Event &) {}, .cannotReport = from.cannotReport, .connectedNote = L"This tool is invented.",
            .app = from.app, .terminalDictation = from.terminalDictation};
}

}  // namespace

std::span<const Tool *const> (*allTools)() = []() -> std::span<const Tool *const> {
    static const auto tools = [] {
        std::array<Tool, std::size(kInvented)> all;
        std::ranges::transform(kInvented, all.begin(), made);
        return all;
    }();
    static const auto list = [] {
        std::array<const Tool *, std::size(kInvented) + 2> all{&codex::tool, &claude::tool};
        std::ranges::transform(tools, all.begin() + 2, [](const Tool &tool) { return &tool; });
        return all;
    }();
    static_assert(list.size() == 20);
    return list;
};

}  // namespace tl
