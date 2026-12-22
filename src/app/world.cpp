#include "app/world.h"

#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <string_view>

#include "core/files.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {
namespace {

namespace fs = std::filesystem;

// What both have in common: the engine is this copy's own.
struct EngineWorld : World {
    std::weak_ptr<Engine> engine;
    explicit EngineWorld(std::weak_ptr<Engine> e) : engine(std::move(e)) {}

    std::vector<SessionInfo> sessions() override {
        const auto there = engine.lock();
        return there ? there->snapshot().sessions : std::vector<SessionInfo>{};
    }
    void togglePause() override {
        if (const auto there = engine.lock()) there->setPaused(!there->snapshot().paused);
    }
    void clearFinished() override {
        if (const auto there = engine.lock()) there->clearFinished();
    }
};

// Keys

// Those that a keyboard sends with the E0 prefix. MapVirtualKey does not say so for all of them.
bool isExtended(WORD key) {
    switch (key) {
        case VK_RCONTROL: case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_APPS: case VK_INSERT: case VK_DELETE:
        case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT: case VK_LEFT: case VK_RIGHT: case VK_UP:
        case VK_DOWN: case VK_SNAPSHOT: case VK_DIVIDE: case VK_NUMLOCK:
            return true;
    }
    return key >= VK_VOLUME_MUTE && key <= VK_MEDIA_PLAY_PAUSE;
}

// The scan code goes with it, as some apps tell keys, and left from right, by that alone.
INPUT keyInput(WORD key, bool up) {
    if (key == VK_CONTROL) key = VK_LCONTROL;
    if (key == VK_SHIFT) key = VK_LSHIFT;
    if (key == VK_MENU) key = VK_LMENU;
    const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = key;
    input.ki.wScan = key == VK_SNAPSHOT ? 0x37 : static_cast<WORD>(MapVirtualKeyExW(key, MAPVK_VK_TO_VSC, layout));
    input.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (isExtended(key) ? KEYEVENTF_EXTENDEDKEY : 0);
    return input;
}

// False if Windows took less than all, as it does while the lock screen or a consent prompt is up.
bool send(std::vector<INPUT> &inputs) {
    const UINT count = static_cast<UINT>(inputs.size());
    return !count || SendInput(count, inputs.data(), sizeof(INPUT)) == count;
}

// Windows

// The file name of the program a window is of, in lower case. Empty if it may not be asked.
std::wstring programOf(HWND window) {
    // A console's window is said to be of the program in it, which may be Claude Code's own claude.exe.
    wchar_t kind[64] = L"";
    GetClassNameW(window, kind, static_cast<int>(std::size(kind)));
    if (std::wstring_view(kind) == L"ConsoleWindowClass") return L"conhost.exe";

    DWORD id = 0;
    GetWindowThreadProcessId(window, &id);
    const HANDLE process = id ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id) : nullptr;
    if (!process) return {};
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    const BOOL named = QueryFullProcessImageNameW(process, 0, path.data(), &length);
    CloseHandle(process);
    if (!named) return {};
    path.resize(length);
    std::wstring name = path.substr(path.rfind(L'\\') + 1);
    CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
    return name;
}

bool isTerminal(std::wstring_view program) {
    constexpr std::wstring_view kTerminals[] = {L"windowsterminal.exe", L"conhost.exe", L"powershell.exe", L"pwsh.exe",
                                                L"cmd.exe", L"wezterm-gui.exe", L"alacritty.exe"};
    return std::ranges::find(kTerminals, program) != std::end(kTerminals);
}

struct Search {
    const Tool *tool;  // nullptr for a terminal
    HWND found = nullptr;
};

// The front one first, so the first that fits is the one used last.
BOOL CALLBACK look(HWND window, LPARAM lParam) {
    auto &search = *reinterpret_cast<Search *>(lParam);
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) || !GetWindowTextLengthW(window) ||
        GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
        return TRUE;
    const std::wstring program = programOf(window);
    if (!(search.tool ? runsAs(*search.tool, program) : isTerminal(program))) return TRUE;
    search.found = window;
    return FALSE;
}

bool bringWindow(const Tool *tool) {
    Search search{tool};
    EnumWindows(look, reinterpret_cast<LPARAM>(&search));
    if (!search.found) return false;
    if (IsIconic(search.found)) ShowWindowAsync(search.found, SW_RESTORE);  // which does not wait for it
    SetForegroundWindow(search.found);
    return true;
}

// The shell

// file is one path or address, and is not read as a command line. Shows nothing if it fails.
bool shellOpen(const std::wstring &file, const std::wstring &folder = {}) {
    AllowSetForegroundWindow(ASFW_ANY);  // it may be a program already running that comes forward
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpFile = file.c_str();
    info.lpDirectory = folder.empty() ? nullptr : folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) != FALSE;
}

// Whether some app opens such links. If none does, Windows would offer to look for one in its shop.
bool hasApp(const wchar_t *scheme) {
    IApplicationAssociationRegistration *registration = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ApplicationAssociationRegistration, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IApplicationAssociationRegistration, reinterpret_cast<void **>(&registration))))
        return false;
    LPWSTR name = nullptr;
    const bool found = SUCCEEDED(registration->QueryCurrentDefault(scheme, AT_URLPROTOCOL, AL_EFFECTIVE, &name));
    CoTaskMemFree(name);
    registration->Release();
    return found;
}

// The integrity level of a process, or nothing if it may not be asked.
std::optional<DWORD> integrity(HANDLE process) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return std::nullopt;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    DWORD size = 0;
    const BOOL told = GetTokenInformation(token, TokenIntegrityLevel, buffer, sizeof buffer, &size);
    CloseHandle(token);
    if (!told) return std::nullopt;
    const PSID sid = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(buffer)->Label.Sid;
    return *GetSidSubAuthority(sid, static_cast<DWORD>(*GetSidSubAuthorityCount(sid) - 1));
}

// In front of a program running as administrator Windows drops the keys we send, says that it took them, and
// tells us that no key is down. So nothing it says there can be relied on.
bool frontHearsUs() {
    DWORD id = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &id);
    if (!id) return true;  // nothing is in front, as for a moment between two windows
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!process) return false;
    const auto theirs = integrity(process), own = integrity(GetCurrentProcess());
    CloseHandle(process);
    return theirs && own && *theirs <= *own;
}

struct RealWorld : EngineWorld {
    using EngineWorld::EngineWorld;

    void down(const tl::Chord &chord) override {
        std::vector<INPUT> inputs;
        for (const uint16_t key : chord.keys) inputs.push_back(keyInput(key, false));
        send(inputs);
    }
    bool up(const tl::Chord &chord) override {
        std::vector<INPUT> inputs;
        for (auto key = chord.keys.rbegin(); key != chord.keys.rend(); ++key) inputs.push_back(keyInput(*key, true));
        const bool heard = frontHearsUs();  // asked on both sides, as the front may change meanwhile
        return send(inputs) && heard && frontHearsUs() && std::ranges::none_of(inputs, [](const INPUT &input) {
            return (GetAsyncKeyState(input.ki.wVk) & 0x8000) != 0;
        });
    }
    void wheel(int notches, bool ctrl) override {
        INPUT turn{};
        turn.type = INPUT_MOUSE;
        turn.mi.dwFlags = MOUSEEVENTF_WHEEL;
        turn.mi.mouseData = static_cast<DWORD>(notches * WHEEL_DELTA);
        std::vector<INPUT> inputs;
        if (ctrl) inputs.push_back(keyInput(VK_CONTROL, false));
        inputs.push_back(turn);
        if (ctrl) inputs.push_back(keyInput(VK_CONTROL, true));
        send(inputs);
    }
    Front front() override {
        const HWND window = GetForegroundWindow();
        const std::wstring program = window ? programOf(window) : L"";
        const Tool *tool = findProgram(program);
        return {tool, !tool && isTerminal(program), program};
    }
    unsigned frontProcess() override {
        DWORD id = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &id);
        return id;
    }
    bool modifierHeld() override {
        return std::ranges::any_of(std::initializer_list<int>{VK_CONTROL, VK_SHIFT, VK_MENU, VK_LWIN, VK_RWIN},
                                   [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; });
    }
    bool openLink(const std::string &uri) override {
        const std::string scheme = linkScheme(uri);
        return !scheme.empty() && hasApp(wide(scheme).c_str()) && shellOpen(wide(uri));
    }
    bool openTarget(const std::string &target) override {
        if (!safeTarget(target)) return false;
        const std::wstring file = wide(target);
        if (target[1] == 't' || target[1] == 'T') return shellOpen(file);  // http or https
        // Windows tries other names for a path that is not there, such as C:\Program.exe.
        if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
        return shellOpen(file, fs::path(file).parent_path().native());
    }
    bool bringForward(const Tool &tool) override { return bringWindow(&tool); }
    bool bringTerminalForward() override { return bringWindow(nullptr); }
    bool startApp(const Tool &tool) override {
        return tool.app && tool.app->startId && shellOpen(L"shell:AppsFolder\\" + std::wstring(tool.app->startId));
    }
    void lockPc() override { LockWorkStation(); }
};

struct Hotkeys : Grabber {
    static constexpr int kModifiers = 16;  // every combination of Alt, Ctrl, Shift and Win
    HWND window;
    explicit Hotkeys(HWND w) : window(w) {}

    // The key works too while the user, or an action, holds a modifier. Only the bare one has to be free.
    bool grab(int key) override {
        for (int modifiers = 0; modifiers < kModifiers; modifiers++)
            if (!RegisterHotKey(window, key + kKeys * modifiers, static_cast<UINT>(modifiers) | MOD_NOREPEAT,
                                static_cast<UINT>(VK_F19 + key)) &&
                modifiers == 0)
                return false;
        return true;
    }
    void letGo(int key) override {
        for (int modifiers = 0; modifiers < kModifiers; modifiers++) UnregisterHotKey(window, key + kKeys * modifiers);
    }
    bool held(int key) override { return (GetAsyncKeyState(VK_F19 + key) & 0x8000) != 0; }
};

// Simulated

struct SimulatedWorld : EngineWorld {
    fs::path folder;
    SimulatedWorld(std::weak_ptr<Engine> e, fs::path f) : EngineWorld(std::move(e)), folder(std::move(f)) {}

    void down(const tl::Chord &chord) override { say("down " + name(chord)); }
    bool up(const tl::Chord &chord) override { return say("up " + name(chord)); }
    void wheel(int notches, bool ctrl) override { say("wheel " + std::to_string(notches) + (ctrl ? " ctrl" : "")); }
    Front front() override {
        std::string text;
        try {
            text = readFile(folder / L"front.txt", true).value_or("");
        } catch (const FileError &) {
            // being written
        }
        text.erase(std::ranges::find_if(text, [](char c) { return c <= ' '; }), text.end());
        const Tool *tool = findTool(text);
        return {tool, text == "terminal", tool && tool->app ? std::wstring(tool->app->programs.front()) : L""};
    }
    unsigned frontProcess() override {  // one for each app
        const auto all = allTools();
        return static_cast<unsigned>(std::ranges::find(all, front().tool) - all.begin());
    }
    bool modifierHeld() override { return false; }
    bool openLink(const std::string &uri) override { return !linkScheme(uri).empty() && say("link " + uri); }
    bool openTarget(const std::string &target) override { return say("open " + target); }
    bool bringForward(const Tool &tool) override { return say("forward " + std::string(tool.hook->id)); }
    bool bringTerminalForward() override { return say("forward terminal"); }
    bool startApp(const Tool &tool) override { return say("start " + std::string(tool.hook->id)); }
    void lockPc() override { say("lock"); }
    void togglePause() override {
        say("pause");
        EngineWorld::togglePause();
    }
    void clearFinished() override {
        say("clear");
        EngineWorld::clearFinished();
    }

private:
    static std::string name(const tl::Chord &chord) {
        const std::string text = chordText(chord);
        return text.empty() && !chord.keys.empty() ? "vk" + std::to_string(chord.keys[0]) : text;
    }
    bool say(const std::string &line) {
        const HANDLE file = CreateFileW((folder / L"actions.txt").c_str(), FILE_APPEND_DATA,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        const std::string text = line + "\r\n";
        DWORD written = 0;
        WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        CloseHandle(file);
        return true;
    }
};

struct SimulatedGrabber : Grabber {
    fs::path file;
    explicit SimulatedGrabber(fs::path f) : file(std::move(f)) {}
    bool grab(int) override { return true; }
    void letGo(int) override {}
    bool held(int) override { return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES; }
};

}  // namespace

std::shared_ptr<World> realWorld(std::weak_ptr<Engine> engine) { return std::make_shared<RealWorld>(std::move(engine)); }

std::shared_ptr<World> simulatedWorld(std::weak_ptr<Engine> engine, fs::path folder) {
    return std::make_shared<SimulatedWorld>(std::move(engine), std::move(folder));
}

std::unique_ptr<Grabber> hotkeys(HWND window) { return std::make_unique<Hotkeys>(window); }

std::function<std::unique_ptr<Grabber>(HWND)> simulatedGrabber(fs::path folder) {
    return [file = std::move(folder) / L"held.txt"](HWND) { return std::make_unique<SimulatedGrabber>(file); };
}

}  // namespace tl
