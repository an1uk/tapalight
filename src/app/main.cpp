// Tapalight. Options: --quit and --disconnect-all (used by the installer), --probe (read-only keypad
// check), and for testing --simulate (no keypad) and --port N. TAPALIGHT_DATA moves the data folder and
// makes this a test copy, with its own instance and pipe names, that never changes what Windows starts.
#include <windows.h>
#include <dbt.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "app/connections.h"
#include "app/control.h"
#include "app/engine.h"
#include "app/hands.h"
#include "app/picker_window.h"
#include "app/theme.h"
#include "app/tray.h"
#include "app/world.h"
#include "core/files.h"
#include "core/json.h"
#include "core/key_keeper.h"
#include "core/text.h"

using namespace tl;
namespace fs = std::filesystem;

namespace {

constexpr int kDefaultPort = 47652;
constexpr UINT kStop = WM_APP, kExit = WM_APP + 1, kSay = WM_APP + 2, kPick = WM_APP + 3;

struct Options {
    std::vector<std::wstring> arguments;
    bool simulate = false, testData = false;
    int port = kDefaultPort;
    fs::path data;

    bool has(const wchar_t *name) const { return std::ranges::find(arguments, name) != arguments.end(); }
};

Options readOptions() {
    Options options;
    int count = 0;
    if (wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count)) {
        options.arguments.assign(arguments + std::min(count, 1), arguments + count);
        LocalFree(arguments);
    }
    options.simulate = options.has(L"--simulate");
    const auto at = std::ranges::find(options.arguments, L"--port");
    if (at != options.arguments.end() && at + 1 != options.arguments.end()) {
        wchar_t *end = nullptr;
        const long port = std::wcstol((at + 1)->c_str(), &end, 10);
        if (end != (at + 1)->c_str() && !*end) options.port = static_cast<int>(port);
    }
    if (const auto folder = environment(L"TAPALIGHT_DATA")) {
        options.testData = true;
        options.data = *folder;
    } else {
        PWSTR local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
            options.data = fs::path(local) / L"Tapalight";
        CoTaskMemFree(local);
        // A pretend keypad must never touch the record of what is on the real one.
        if (options.simulate) options.data /= L"simulate";
    }
    return options;
}

// The pretend keypad keeps its records from one connection to the next. Each request about a key adds a line to
// keypad.txt in the data folder, with the first layer that was written; each write to a light adds one to
// lights.txt, with its first slot.
struct Pretend : LedPort {
    std::shared_ptr<SimulatedPort> keypad;
    fs::path log, lights;
    Pretend(std::shared_ptr<SimulatedPort> k, const fs::path &data)
        : keypad(std::move(k)), log(data / L"keypad.txt"), lights(data / L"lights.txt") {}
    Record read(int led) override { return keypad->read(led); }
    void write(int led, const Record &record, const Record &original) override {
        keypad->write(led, record, original);
        appendLine(lights, std::to_string(led) + " " + toHex(&record[0x10], 8));
    }
    Record readKey(int key) override {
        appendLine(log, "read " + std::to_string(key));
        return keypad->readKey(key);
    }
    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        keypad->writeKey(key, record, original, lent);
        appendLine(log, "write " + std::to_string(key) + " " + toHex(&record[0x10], 8));
    }
};

// With --simulate nothing made here looks for a device.
Connect connector(const Options &options) {
    if (!options.simulate) return openKeypad;
    return [keypad = std::make_shared<SimulatedPort>(), data = options.data] {
        return std::make_unique<Pretend>(keypad, data);
    };
}

std::function<Keypad()> checker(const Options &options) {
    if (!options.simulate) return checkKeypad;
    return [] { return Keypad::Connected; };
}

// What theme.txt in the data folder says Windows is set to, in words: dark, contrast, and old for a Windows without
// dark windows. Not what this PC is set to.
ThemeSetting simulatedTheme(const fs::path &data) {
    std::string words;
    try {
        words = readFile(data / L"theme.txt", true).value_or("");
    } catch (const FileError &) {
        // being written
    }
    const auto says = [&](const char *word) { return words.find(word) != std::string::npos; };
    return {says("dark"), says("contrast"), !says("old")};
}

std::shared_ptr<Desk> deskOf(const Options &options) {
    return options.simulate ? simulatedDesk(options.data) : realDesk();
}

std::wstring suffixOf(const Options &options) {
    return instanceSuffix(options.testData ? options.data : fs::path());
}

// Whether an instance holds that mutex, answering or not.
bool instanceExists(const std::wstring &mutex) {
    if (const HANDLE found = OpenMutexW(SYNCHRONIZE, FALSE, mutex.c_str())) {
        CloseHandle(found);
        return true;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;  // there, but not ours to open
}

// What the running app's answer comes to, once its process has ended.
int afterAnswer(const std::string &answer) {
    const size_t space = answer.find(' ');
    if (space != std::string::npos) {
        const DWORD id = std::strtoul(answer.c_str() + space + 1, nullptr, 10);
        if (const HANDLE process = id ? OpenProcess(SYNCHRONIZE, FALSE, id) : nullptr) {
            const DWORD ended = WaitForSingleObject(process, 10000);
            CloseHandle(process);
            if (ended != WAIT_OBJECT_0) return 2;
        }
    }
    return answer.substr(0, space) == "restored" ? 0 : 2;
}

// 0 once nothing is running and the lighting and keys are the user's own; 2 if that cannot be said. The keypad is
// touched here only when no app is running, and the uninstaller deletes the saved lighting on a 0.
int quit(const Options &options) {
    const std::wstring suffix = suffixOf(options), pipe = pipeName(suffix), mutex = mutexName(suffix);
    const ULONGLONG end = GetTickCount64() + 20000;
    for (;;) {
        const ULONGLONG now = GetTickCount64();
        const unsigned left = now < end ? static_cast<unsigned>(end - now) : 0;
        if (const auto answer = sendControl(pipe, "quit", std::max(left, 1000u))) return afterAnswer(*answer);
        if (!instanceExists(mutex)) break;
        if (GetTickCount64() >= end) return 2;
        Sleep(200);  // starting, busy or held by someone else
    }
    StatusBoard board;
    LightingStore store(options.data);
    KeypadLights lights(store);
    const Connect connect = connector(options);
    Controller controller(board, lights, connect);
    controller.setLooks(loadConfig(options.data).looks);
    KeyKeeper keeper(options.data, connect, deskOf(options));
    const bool lightsBack = controller.restore(), keysBack = keeper.keep({});
    keeper.finish();
    return lightsBack && keysBack ? 0 : 2;
}

void writeLines(const fs::path &file, const std::vector<std::string> &lines) {
    std::string text;
    for (const std::string &line : lines) text += line + "\r\n";
    writeFile(file, text);
}

// Read-only hardware check: writes what it found to probe.txt. Sends no lighting writes.
int probe(const Options &options) {
    std::vector<std::string> lines;
    bool ok = false;
    try {
        const auto port = connector(options)();
        for (int led = 0; led < kLeds; led++) {
            std::string line = "LED " + std::to_string(led) + ": ";
            for (const uint8_t byte : port->read(led)) {
                char hex[3];
                std::snprintf(hex, sizeof hex, "%02X", byte);
                line += hex;
            }
            lines.push_back(line);
        }
        ok = true;
    } catch (const std::exception &e) {
        lines.push_back(e.what());
    }
    writeLines(options.data / L"probe.txt", lines);
    return ok ? 0 : 1;
}

// 1 if a settings file could not be changed; the reason is left in last-error.txt.
int disconnectAll(const Options &options) {
    Connections connections(options.data);
    std::vector<std::string> errors;
    for (const Tool *tool : allTools()) {
        try {
            connections.disconnect(*tool);
        } catch (const std::exception &e) {
            errors.push_back(e.what());
        }
    }
    if (errors.empty()) return 0;
    writeLines(options.data / L"last-error.txt", errors);
    return 1;
}

// The engine reports changes before there is a window to tell, and faster than one need be told.
struct Told {
    std::atomic<HWND> window = nullptr;
    std::atomic<bool> pending = false;

    // From the thread that does the actions. Only the last is kept, if one comes before the other was shown.
    void say(const std::string &text) {
        {
            const std::lock_guard lock(mutex);
            words = text;
        }
        if (const HWND to = window) PostMessageW(to, kSay, 0, 0);
    }
    std::string said() {
        const std::lock_guard lock(mutex);
        return std::exchange(words, {});
    }
    // From that thread too: the list to choose from, as it is now. It is kept, as nothing means that it is closed.
    void pick(const std::optional<PickerView> &view) {
        {
            const std::lock_guard lock(mutex);
            list = view;
        }
        if (const HWND to = window) PostMessageW(to, kPick, 0, 0);
    }
    std::optional<PickerView> picking() {
        const std::lock_guard lock(mutex);
        return list;
    }

private:
    std::mutex mutex;
    std::string words;
    std::optional<PickerView> list;
};

struct Host {
    Engine *engine;
    Hands *hands;
    Tray *tray;
    Told *told;
    PickerWindow *picker;

    void updateHands() {
        try {
            const Snapshot snapshot = engine->snapshot();
            hands->set(snapshot.keys, snapshot.keysTaken);
        } catch (const std::exception &) {
            // out of memory: the app must stay up, and the engine soon tells of a change again
        }
    }
    // Before the keypad, which may take seconds, and again for a key pressed meanwhile. The list has been closed by
    // then, but this thread would only hear of it afterwards.
    void lettingGo(void (Engine::*restore)()) {
        hands->releaseAll();
        picker->show(std::nullopt, tray->looks());
        (engine->*restore)();
        updateHands();
        hands->releaseAll();
        picker->show(std::nullopt, tray->looks());
    }
    bool stop() {
        hands->stop();
        picker->show(std::nullopt, tray->looks());
        return engine->stop();
    }
};

// A top-level window that is never shown: only such a window hears of sleep, sign-out and shutdown.
LRESULT CALLBACK events(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *host = reinterpret_cast<Host *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (host) {
        // Cleared here, where every message loop brings it (a message box, a menu and a drag have their
        // own), and before the change is read, so that one made meanwhile is told again.
        if (message == Tray::kChanged) {
            host->told->pending = false;
            host->updateHands();
        }
        if (host->tray->message(message, wParam, lParam)) return 0;
        Engine *engine = host->engine;
        switch (message) {
            case WM_POWERBROADCAST:
                if (wParam == PBT_APMSUSPEND)
                    host->lettingGo(&Engine::sleep);
                else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND)
                    engine->wake();
                return TRUE;
            case WM_QUERYENDSESSION:
                host->lettingGo(&Engine::endingSession);
                return TRUE;
            case WM_DEVICECHANGE:
                if (wParam == DBT_DEVNODES_CHANGED) engine->deviceChanged();
                return TRUE;
            case WM_ENDSESSION:
                if (wParam) host->lettingGo(&Engine::endingSession);
                return 0;
            case kSay:
                try {
                    if (const std::string text = host->told->said(); !text.empty()) host->tray->say(wide(text));
                } catch (const std::exception &) {
                    // out of memory: it is only a hint
                }
                return 0;
            case kPick:
                try {
                    host->picker->show(host->told->picking(), host->tray->looks());
                } catch (const std::exception &) {
                    // out of memory: the list closes by itself
                }
                return 0;
            case kStop:
                host->tray->close();
                return host->stop() ? 1 : 0;
        }
    }
    if (message == kExit) {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(window, message, wParam, lParam);
}

int run(const Options &options, HINSTANCE instance) {
    const std::wstring mutex = mutexName(suffixOf(options));
    const HANDLE single = CreateMutexW(nullptr, TRUE, mutex.c_str());
    const DWORD error = GetLastError();  // before anything else can change it
    if (!single || error == ERROR_ALREADY_EXISTS) return 0;

    const auto told = std::make_shared<Told>();  // the engine thread may outlive this function
    std::shared_ptr<Engine> engine;
    try {
        const auto changed = [told] {
            const HWND to = told->window;
            if (to && !told->pending.exchange(true) && !PostMessageW(to, Tray::kChanged, 0, 0)) told->pending = false;
        };
        engine = std::make_shared<Engine>(options.port, options.data, connector(options), deskOf(options),
                                          checker(options), changed,
                                          // Its own, as the window's belong to another thread.
                                          [own = std::make_shared<Connections>(options.data)](const Tool &tool) {
                                              return own->reviewsItself(tool);
                                          });
    } catch (const PortTaken &e) {
        MessageBoxW(nullptr, wide(e.what()).c_str(), L"Tapalight", MB_OK);
        return 1;
    }

    WNDCLASSW kind{};
    kind.lpfnWndProc = events;
    kind.hInstance = instance;
    kind.lpszClassName = L"Tapalight.Events";
    RegisterClassW(&kind);
    const HWND window = CreateWindowExW(0, kind.lpszClassName, L"Tapalight", WS_OVERLAPPED, 0, 0, 0, 0, nullptr,
                                        nullptr, instance, nullptr);
    if (!window) return 1;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // the window names its controls through COM
    // A test copy, or one with a pretend keypad, never changes what Windows starts.
    Connections connections(options.data, !options.testData && !options.simulate);
    // With --simulate no hotkey is taken, no key sent and nothing opened.
    const auto world = [&] {
        const Pick pick = [told](const std::optional<PickerView> &view) { told->pick(view); };
        if (options.simulate) return simulatedWorld(engine, options.data, pick);
        return realWorld(engine, [told](const std::string &text) { told->say(text); }, pick);
    };
    Hands hands(world(), options.simulate ? simulatedGrabber(options.data) : hotkeys);
    if (options.simulate) readThemeFrom([data = options.data] { return simulatedTheme(data); });
    PickerWindow picker(instance, options.simulate);
    Host host{engine.get(), &hands, nullptr, told.get(), &picker};
    Tray tray(instance, window, *engine, hands, connections, options.data,
              // One of its own, as the other belongs to the thread of the keys.
              [own = world()](const std::string &address) { return own->openLink(address) || own->openTarget(address); },
              [&host] { return host.stop(); }, [window] { PostMessageW(window, kExit, 0, 0); });
    host.tray = &tray;
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&host));
    told->window = window;
    engine->start();
    const auto frontChanged = [engine] { engine->frontChanged(); };
    const std::shared_ptr<void> watch =
        options.simulate ? watchSimulatedFront(options.data, frontChanged) : watchFront(frontChanged);

    serveControl(
        pipeName(suffixOf(options)),
        [window](const std::string &command) -> std::string {
            if (command != "quit") return "unknown";
            DWORD_PTR restored = 0;
            if (!SendMessageTimeoutW(window, kStop, 0, 0, SMTO_NORMAL, 10000, &restored)) restored = 0;
            return (restored ? "restored " : "failed ") + std::to_string(GetCurrentProcessId());
        },
        // Only now that the asker has its answer may the process end.
        [window](const std::string &command) {
            if (command == "quit") PostMessageW(window, kExit, 0, 0);
        });

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (const HWND dialog = tray.dialog(); dialog && IsDialogMessageW(dialog, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    told->window = nullptr;
    SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    tray.close();
    host.stop();
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    try {
        const Options options = readOptions();
        if (options.data.empty()) return 1;
        if (options.has(L"--probe")) return probe(options);
        if (options.has(L"--quit")) return quit(options);
        if (options.has(L"--disconnect-all")) return disconnectAll(options);
        return run(options, instance);
    } catch (const std::exception &) {
        return 1;  // no console to tell, and no dialog that would hold up the installer
    }
}
