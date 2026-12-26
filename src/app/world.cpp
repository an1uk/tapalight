#include "app/world.h"

#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <string_view>

#include "core/files.h"
#include "core/json.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {
namespace {

namespace fs = std::filesystem;

// What both have in common: the engine is this copy's own.
struct EngineWorld : World {
    std::weak_ptr<Engine> engine;
    Pick pick;
    bool picking = false;
    EngineWorld(std::weak_ptr<Engine> e, Pick p) : engine(std::move(e)), pick(std::move(p)) {}

    std::vector<SessionInfo> sessions() override {
        const auto there = engine.lock();
        return there ? there->snapshot().sessions : std::vector<SessionInfo>{};
    }
    std::vector<std::wstring> layoutNames() override {
        const auto there = engine.lock();
        return there ? there->snapshot().layoutNames : std::vector<std::wstring>{};
    }
    void switchLayout(const std::wstring &name) override {
        if (const auto there = engine.lock()) there->requestLayout(name);
    }
    void manageChat(const SessionInfo &chat, const PickerOption &choice) override {
        const auto there = engine.lock();
        if (!there) return;
        switch (choice.command) {
            case PickerCommand::Pin:
            case PickerCommand::Unpin:
                return there->pin(choice.slot, chat, choice.command == PickerCommand::Pin);
            case PickerCommand::Clear: return there->dismissFinished({choice.completion});
            case PickerCommand::Remind: return there->remind(choice.request.serial, choice.reminder);
            default: break;
        }
    }
    void togglePause() override {
        if (const auto there = engine.lock()) there->setPaused(!there->snapshot().paused);
    }
    void clearFinished() override {
        if (const auto there = engine.lock()) there->clearFinished();
    }
    void holding(int key, DictationCue cue) override {
        if (const auto there = engine.lock()) there->setHolding(key, cue);
    }
    void letGoOfLent() override {
        if (const auto there = engine.lock()) there->letGoOfLent();
    }
    std::pair<const Tool *, double> lentTo() override {
        const auto there = engine.lock();
        return there ? there->snapshot().lentTo : std::pair<const Tool *, double>{};
    }
    void showPicker(const std::optional<PickerView> &view) override {
        if (const auto there = engine.lock(); there && picking != view.has_value()) there->setPicking(view.has_value());
        picking = view.has_value();
        pick(view);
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

// Whether keys go to the user's own desktop, and not to the lock screen or a consent prompt, which tell us nothing.
bool desktopIsOurs() {
    const HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (desktop) CloseDesktop(desktop);
    return desktop != nullptr;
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

// Those that have a terminal and AI chats within them.
bool isEditor(std::wstring_view program) {
    constexpr std::wstring_view kEditors[] = {L"code.exe", L"code - insiders.exe", L"cursor.exe"};
    return std::ranges::find(kEditors, program) != std::end(kEditors);
}

// Local terminals whose window belongs to a program of a fixed name. Each is a place where Accept presses Enter, so
// one that only reaches other computers stays out. Also listed in docs/details.md.
bool isTerminal(std::wstring_view program) {
    static constexpr std::wstring_view kTerminals[] = {
        L"windowsterminal.exe", L"conhost.exe", L"powershell.exe", L"pwsh.exe", L"cmd.exe",
        L"wezterm-gui.exe", L"alacritty.exe", L"mintty.exe", L"conemu64.exe", L"conemu.exe",
    };
    // programOf() gives lower case: a capital here would never match.
    static_assert(std::ranges::none_of(kTerminals, [](std::wstring_view name) {
        return std::ranges::any_of(name, [](wchar_t c) { return c >= L'A' && c <= L'Z'; });
    }));
    return std::ranges::find(kTerminals, program) != std::end(kTerminals);
}

Front frontOf(HWND window) {
    const std::wstring program = window ? programOf(window) : L"";
    const Tool *tool = findProgram(program);
    return {tool, !tool && isTerminal(program), program, !tool && isEditor(program)};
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
    std::function<void(const std::string &)> show;
    RealWorld(std::weak_ptr<Engine> e, std::function<void(const std::string &)> s, Pick p)
        : EngineWorld(std::move(e), std::move(p)), show(std::move(s)) {}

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
    Front front() override { return frontOf(GetForegroundWindow()); }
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
    void tell(const std::string &text) override { show(text); }
    void lockPc() override { LockWorkStation(); }
};

struct RealDesk : Desk {
    Front last;
    std::mutex mutex;  // for what is below, as keys are let go of on another thread too
    HKL layout = GetKeyboardLayout(0);
    std::vector<std::pair<KeypadKey, std::vector<uint16_t>>> made;  // what Windows makes of each key given

    Front front() override {
        // For a moment between two windows there is none, which is no reason to change a key.
        if (const HWND window = GetForegroundWindow()) last = frontOf(window);
        return last;
    }
    std::vector<ScanCodes> layouts() override {
        const auto codes = [](HKL of) {
            return [of](uint16_t key) { return static_cast<uint16_t>(MapVirtualKeyExW(key, MAPVK_VK_TO_VSC_EX, of)); };
        };
        const std::lock_guard lock(mutex);
        // Each window may have its own. Some, such as a console's, do not say.
        const DWORD thread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
        if (const HKL now = thread ? GetKeyboardLayout(thread) : nullptr) layout = now;
        HKL all[32];
        const int count = GetKeyboardLayoutList(static_cast<int>(std::size(all)), all);
        std::vector<ScanCodes> found{codes(layout)};
        for (int i = 0; i < count; i++)
            if (all[i] != layout) found.push_back(codes(all[i]));
        return found;
    }
    bool down(const KeypadKey &key) override {
        const auto keys = virtualKeysOf(key);
        return !keys.empty() && std::ranges::all_of(keys, isDown);
    }
    bool letGo(const KeypadKey &key) override {
        const auto heard = [] { return desktopIsOurs() && frontHearsUs(); };
        const bool before = heard();  // asked on both sides, as the front may change meanwhile
        if (down(key)) {
            std::vector<INPUT> inputs;
            for (const uint16_t one : virtualKeysOf(key)) inputs.push_back(keyInput(one, true));
            if (!send(inputs)) return false;
        }
        return before && heard() && !down(key);
    }
    void given(const KeypadKey &key) override {
        const std::lock_guard lock(mutex);
        std::erase_if(made, [&](const auto &one) { return one.first == key; });
        made.emplace_back(key, translated(key));
    }

private:
    static bool isDown(uint16_t key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }
    std::vector<uint16_t> virtualKeysOf(const KeypadKey &key) {
        const std::lock_guard lock(mutex);
        const auto known = std::ranges::find_if(made, [&](const auto &one) { return one.first == key; });
        return known != made.end() ? known->second : translated(key);
    }
    std::vector<uint16_t> translated(const KeypadKey &key) const {
        return virtualKeys(key, [this](uint16_t scanCode) {
            return static_cast<uint16_t>(MapVirtualKeyExW(scanCode, MAPVK_VSC_TO_VK, layout));
        });
    }
};

// Windows gives the hook no word of its own to pass on.
std::function<void()> tellOfFront;

void CALLBACK foreground(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    if (tellOfFront) tellOfFront();
}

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

// Empty if it is not there or is being written.
std::string wordIn(const fs::path &file) {
    std::string text;
    try {
        text = readFile(file, true).value_or("");
    } catch (const FileError &) {
        // being written
    }
    text.erase(std::ranges::find_if(text, [](char c) { return c <= ' '; }), text.end());
    return text;
}

Front simulatedFront(const fs::path &folder) {
    const std::string text = wordIn(folder / L"front.txt");
    const Tool *tool = findTool(text);
    return {tool, text == "terminal", tool && tool->app ? std::wstring(tool->app->programs.front()) : L"",
            text == "editor"};
}

struct SimulatedDesk : Desk {
    fs::path folder;
    explicit SimulatedDesk(fs::path f) : folder(std::move(f)) {}

    Front front() override { return simulatedFront(folder); }
    std::vector<ScanCodes> layouts() override {
        const auto codes = [](bool french) { return [=](uint16_t key) { return simulatedScanCode(french, key); }; };
        const bool french = wordIn(folder / L"layout.txt") == "french";
        return {codes(french), codes(!french)};
    }
    bool down(const KeypadKey &key) override {
        try {
            return readFile(folder / L"down.txt", true).value_or("").find(text(key)) != std::string::npos;
        } catch (const FileError &) {
            return false;  // being written
        }
    }
    bool letGo(const KeypadKey &key) override {
        if (!down(key)) return true;
        appendLine(folder / L"actions.txt", "let go " + text(key));
        DeleteFileW((folder / L"down.txt").c_str());
        return true;
    }

private:
    static std::string text(const KeypadKey &key) {
        const uint8_t bytes[] = {key.mode, key.value, key.code};
        return toHex(bytes, sizeof bytes);
    }
};

struct FolderWatch {
    HANDLE change, wait = nullptr;
    std::function<void()> changed;

    FolderWatch(const fs::path &folder, std::function<void()> tell) : changed(std::move(tell)) {
        std::error_code ignored;
        fs::create_directories(folder, ignored);
        change = FindFirstChangeNotificationW(folder.c_str(), FALSE,
                                              FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
        if (change != INVALID_HANDLE_VALUE) RegisterWaitForSingleObject(&wait, change, told, this, INFINITE, 0);
    }
    ~FolderWatch() {
        if (wait) UnregisterWaitEx(wait, INVALID_HANDLE_VALUE);
        if (change != INVALID_HANDLE_VALUE) FindCloseChangeNotification(change);
    }
    FolderWatch(const FolderWatch &) = delete;
    FolderWatch &operator=(const FolderWatch &) = delete;

    static void CALLBACK told(void *self, BOOLEAN) {
        const auto &watch = *static_cast<FolderWatch *>(self);
        FindNextChangeNotification(watch.change);  // before looking, so that nothing after it is missed
        watch.changed();
    }
};

struct SimulatedWorld : EngineWorld {
    fs::path folder;
    std::string list;  // as last told
    SimulatedWorld(std::weak_ptr<Engine> e, fs::path f, Pick p)
        : EngineWorld(std::move(e), std::move(p)), folder(std::move(f)) {}

    void down(const tl::Chord &chord) override { say("down " + name(chord)); }
    bool up(const tl::Chord &chord) override { return say("up " + name(chord)); }
    void wheel(int notches, bool ctrl) override { say("wheel " + std::to_string(notches) + (ctrl ? " ctrl" : "")); }
    Front front() override { return simulatedFront(folder); }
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
    void tell(const std::string &text) override { say("tell " + text); }
    void lockPc() override { say("lock"); }
    void togglePause() override {
        say("pause");
        EngineWorld::togglePause();
    }
    void clearFinished() override {
        say("clear");
        EngineWorld::clearFinished();
    }
    // How many rows there are, and which is chosen, counted from 1.
    void showPicker(const std::optional<PickerView> &view) override {
        const std::string now = view && !view->rows.empty() ? "list " + std::to_string(view->rows.size()) + " " +
                                                                  std::to_string(view->chosen + 1)
                                                            : "list closed";
        if (std::exchange(list, now) != now) say(now);
        EngineWorld::showPicker(view);
    }

private:
    static std::string name(const tl::Chord &chord) {
        const std::string text = chordText(chord);
        return text.empty() && !chord.keys.empty() ? "vk" + std::to_string(chord.keys[0]) : text;
    }
    bool say(const std::string &line) { return appendLine(folder / L"actions.txt", line); }
};

struct SimulatedGrabber : Grabber {
    fs::path file;
    explicit SimulatedGrabber(fs::path f) : file(std::move(f)) {}
    bool grab(int) override { return true; }
    void letGo(int) override {}
    bool held(int) override { return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES; }
};

}  // namespace

std::shared_ptr<Desk> realDesk() { return std::make_shared<RealDesk>(); }

std::shared_ptr<Desk> simulatedDesk(fs::path folder) { return std::make_shared<SimulatedDesk>(std::move(folder)); }

std::shared_ptr<void> watchFront(std::function<void()> changed) {
    tellOfFront = std::move(changed);
    const HWINEVENTHOOK hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, foreground, 0,
                                               0, WINEVENT_OUTOFCONTEXT);
    return {hook, [](HWINEVENTHOOK made) {
                if (made) UnhookWinEvent(made);
                tellOfFront = nullptr;
            }};
}

std::shared_ptr<void> watchSimulatedFront(const fs::path &folder, std::function<void()> changed) {
    return std::make_shared<FolderWatch>(folder, std::move(changed));
}

std::shared_ptr<World> realWorld(std::weak_ptr<Engine> engine, std::function<void(const std::string &)> tell,
                                 Pick pick) {
    return std::make_shared<RealWorld>(std::move(engine), std::move(tell), std::move(pick));
}

std::shared_ptr<World> simulatedWorld(std::weak_ptr<Engine> engine, fs::path folder, Pick pick) {
    return std::make_shared<SimulatedWorld>(std::move(engine), std::move(folder), std::move(pick));
}

std::unique_ptr<Grabber> hotkeys(HWND window) { return std::make_unique<Hotkeys>(window); }

std::function<std::unique_ptr<Grabber>(HWND)> simulatedGrabber(fs::path folder) {
    return [file = std::move(folder) / L"held.txt"](HWND) { return std::make_unique<SimulatedGrabber>(file); };
}

}  // namespace tl
