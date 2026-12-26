// The engine with a keypad that exists only in memory, and a data folder of each test's own.
#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "actions/action.h"
#include "app/engine.h"
#include "check.h"
#include "temp.h"
#include "tools/tool.h"

using namespace tl;

namespace {

// Shared with the engine thread: read the records only after a call that waits for it.
struct Pad {
    SimulatedPort port;
    std::atomic<bool> gone = false;
    std::atomic<bool> lightsFail = false, keysFail = false;
    std::atomic<int> connects = 0, keyReads = 0, keyWrites = 0;
    std::atomic<int> checks = 0, slow = 0;  // slow: milliseconds each read takes
    std::atomic<int> slowKeys = 0;          // the same for those of a key
    std::function<void(const Record &)> dialWritten;
    std::mutex mutex;                       // for the keys, where a test looks at them without waiting
};

struct Wrapper : LedPort {
    std::shared_ptr<Pad> pad;
    explicit Wrapper(std::shared_ptr<Pad> p) : pad(std::move(p)) {}
    Record read(int led) override {
        if (pad->slow) Sleep(pad->slow);
        if (pad->gone || pad->lightsFail) throw PortError("No FiiO KB1 found.");
        return pad->port.read(led);
    }
    void write(int led, const Record &record, const Record &original) override {
        pad->port.write(led, record, original);
        if (led == static_cast<int>(Control::Press) && pad->dialWritten) pad->dialWritten(record);
    }
    Record readKey(int key) override {
        ++pad->keyReads;
        if (pad->slowKeys) Sleep(pad->slowKeys);
        if (pad->gone || pad->keysFail) throw PortError("No FiiO KB1 found.");
        const std::lock_guard lock(pad->mutex);
        return pad->port.readKey(key);
    }
    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        ++pad->keyWrites;
        const std::lock_guard lock(pad->mutex);
        pad->port.writeKey(key, record, original, lent);
    }
};

// What is in front and which keys Windows shows as down, for the test to set. Used by the engine thread too.
struct Around : Desk {
    std::mutex mutex;
    std::string inFront;
    bool french = false;
    bool deaf = false;  // Windows takes no release and shows no key as down
    std::vector<KeypadKey> held, letGone;

    Front front() override {
        const std::lock_guard lock(mutex);
        const Tool *tool = findTool(inFront);
        return {tool, inFront == "terminal", tool ? std::wstring(tool->app->programs.front()) : L"",
                inFront == "editor"};
    }
    std::vector<ScanCodes> layouts() override {
        const std::lock_guard lock(mutex);
        const auto layout = [](bool other) { return [other](uint16_t key) { return simulatedScanCode(other, key); }; };
        return {layout(french), layout(!french)};
    }
    bool down(const KeypadKey &key) override {
        const std::lock_guard lock(mutex);
        return !deaf && std::ranges::find(held, key) != held.end();
    }
    bool letGo(const KeypadKey &key) override {
        const std::lock_guard lock(mutex);
        if (deaf) return false;
        if (std::erase(held, key)) letGone.push_back(key);
        return true;
    }
    void setDeaf(bool now) {
        const std::lock_guard lock(mutex);
        deaf = now;
    }
    void hold(std::vector<KeypadKey> keys) {
        const std::lock_guard lock(mutex);
        held = std::move(keys);
    }
    std::vector<KeypadKey> wasLetGo() {
        const std::lock_guard lock(mutex);
        return letGone;
    }
};

// Port 0 takes any free port.
std::unique_ptr<Engine> engine(const std::shared_ptr<Pad> &pad, const fs::path &data, int port = 0,
                               std::shared_ptr<Desk> desk = std::make_shared<Around>(),
                               std::function<bool(const Tool &)> reviewsItself = {}) {
    auto made = std::make_unique<Engine>(
        port, data,
        [pad] {
            ++pad->connects;
            if (pad->gone) throw Absent("No FiiO KB1 found.");
            return std::make_unique<Wrapper>(pad);
        },
        std::move(desk),
        [pad] {
            ++pad->checks;
            return Keypad::Connected;
        },
        [] {}, std::move(reviewsItself));
    made->start();
    return made;
}

bool within(double seconds, const std::function<bool()> &holds) {
    for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000); GetTickCount64() < end;) {
        if (holds()) return true;
        Sleep(10);
    }
    return holds();
}

bool shown(Engine &e, Status status) {
    return within(2, [&] { return e.snapshot().shown == status; });
}

// A UDP socket bound to a free loopback port, which it reports.
SOCKET boundSocket(int &port) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(bind(s, reinterpret_cast<sockaddr *>(&at), sizeof at) == 0);
    int size = sizeof at;
    getsockname(s, reinterpret_cast<sockaddr *>(&at), &size);
    port = ntohs(at.sin_port);
    return s;
}

// The suggested layout, of which the dial and its press need nothing from Tapalight.
constexpr unsigned kThree = 1u << static_cast<int>(Control::Left) | 1u << static_cast<int>(Control::Middle) |
                            1u << static_cast<int>(Control::Right);

Config suggested() {
    Config config;
    config.keys = findLayout("sessions")->keys;
    return config;
}

bool taken(Engine &e, unsigned bits, double seconds = 2) {
    return within(seconds, [&] { return e.snapshot().keysTaken == bits; });
}

bool assigned(const fs::path &data) {
    return get(data / L"keys.json").find("\"Assigned\": true") != std::string::npos;
}

}  // namespace

TEST(engine_stop_restores_the_users_lighting) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.records;
    auto e = engine(pad, dir.path);
    e->preview(Status::Running);
    REQUIRE(shown(*e, Status::Running));
    CHECK(e->stop());
    CHECK(pad->port.records == own);
    CHECK(get(dir.path / L"lighting2.json").find("\"Painted\": false") != std::string::npos);
    CHECK(e->stop());  // asking again gives the same answer
}

TEST(engine_preview_ends_on_time) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    Sleep(300);  // part-way through one of the engine's waits
    const ULONGLONG from = GetTickCount64();
    e->preview(Status::Done);
    REQUIRE(shown(*e, Status::Done));
    REQUIRE(within(5, [&] { return e->snapshot().shown == Status::Idle; }));
    const ULONGLONG took = GetTickCount64() - from;
    CHECK(took >= 2900 && took < 3400);
}

TEST(engine_sleep_restores_and_paints_nothing_until_wake) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.records;
    auto e = engine(pad, dir.path);
    e->preview(Status::Running);
    REQUIRE(shown(*e, Status::Running));
    e->sleep();
    CHECK(pad->port.records == own);
    CHECK(e->snapshot().shown == Status::Idle);
    e->preview(Status::Done);
    Sleep(200);
    CHECK(e->snapshot().shown == Status::Idle);
    e->wake();
    e->preview(Status::Done);
    CHECK(shown(*e, Status::Done));
}

TEST(engine_ending_session_restores_and_stays_quiet) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.records;
    auto e = engine(pad, dir.path);
    e->preview(Status::Running);
    REQUIRE(shown(*e, Status::Running));
    e->endingSession();
    CHECK(pad->port.records == own);
    e->preview(Status::Done);
    Sleep(200);
    CHECK(e->snapshot().shown == Status::Idle);
}

TEST(engine_paints_the_configured_colour) {
    TempDir dir;
    put(dir.path / L"config.json", "{\"Looks\":{\"Running\":{\"Colour\":\"FF0000\"}}}");
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.records;
    auto e = engine(pad, dir.path);
    e->preview(Status::Running);
    REQUIRE(shown(*e, Status::Running));
    e->setPaused(false);
    e->sleep();
    e->wake();
    e->preview(Status::Running);
    REQUIRE(shown(*e, Status::Running));
    Config changed;
    changed.looks.running = {0, 1, 2, 3};
    e->setConfig(changed);
    CHECK(within(2, [&] { return get(dir.path / L"looks.json").find("00010203") != std::string::npos; }));
    CHECK(get(dir.path / L"looks.json").find("00FF0000") != std::string::npos);
    CHECK(e->stop());
    CHECK(pad->port.records == own);
}

TEST(engine_asks_about_the_keypad_only_while_the_window_is_open) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    Sleep(200);
    CHECK(pad->checks == 0);
    CHECK(!e->snapshot().keypad);
    e->setWindowOpen(true);
    CHECK(within(2, [&] { return e->snapshot().keypad == Keypad::Connected; }));
    CHECK(within(5, [&] { return pad->checks >= 2; }));
    e->setWindowOpen(false);
    CHECK(within(2, [&] { return !e->snapshot().keypad; }));
}

TEST(engine_reports_a_config_file_it_could_not_read) {
    TempDir dir;
    put(dir.path / L"config.json", "{}");
    HANDLE held = CreateFileW((dir.path / L"config.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    CloseHandle(held);
    CHECK(within(3, [&] { return e->snapshot().problem.value_or("").find("config.json") != std::string::npos; }));
}

TEST(engine_stop_does_not_wait_for_a_keypad_that_is_gone) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    e->preview(Status::Running);
    REQUIRE(shown(*e, Status::Running));
    pad->gone = true;
    e->sleep();
    CHECK(e->snapshot().restoreOwed);
    CHECK(e->snapshot().problem == "No FiiO KB1 found.");
    const ULONGLONG from = GetTickCount64();
    CHECK(!e->stop());
    CHECK(GetTickCount64() - from < 2000);
}

TEST(engine_hears_datagrams_and_forgets_a_tool) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    int port = 0;
    const SOCKET holder = boundSocket(port);
    CHECK_THROWS(engine(pad, dir.path, port), PortTaken);
    closesocket(holder);

    auto e = engine(pad, dir.path, port);
    int from = 0;
    const SOCKET s = boundSocket(from);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(port));
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const std::string message = "{\"app\":\"claude\",\"hook_event_name\":\"UserPromptSubmit\",\"session_id\":\"s\"}";
    sendto(s, message.data(), static_cast<int>(message.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
    closesocket(s);
    REQUIRE(shown(*e, Status::Running));
    CHECK(e->snapshot().secondsSinceHeard.count("claude") == 1);
    CHECK(e->snapshot().secondsSinceHeard.count("codex") == 0);
    e->forget("claude");
    CHECK(shown(*e, Status::Idle));
    CHECK(e->snapshot().secondsSinceHeard.empty());
}

TEST(engine_restores_ahead_of_the_work_already_waiting) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.records;
    auto e = engine(pad, dir.path);
    pad->slow = 30;  // a repaint now takes about a third of a second
    for (int i = 0; i < 40; i++) e->preview(i % 2 ? Status::Running : Status::Done);
    Sleep(100);
    const ULONGLONG from = GetTickCount64();
    e->sleep();
    CHECK(GetTickCount64() - from < 3000);
    CHECK(pad->port.records == own);
    CHECK(e->stop());
    CHECK(pad->port.records == own);
}

TEST(engine_drops_events_once_a_thousand_are_waiting) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.records;
    int port = 0;
    closesocket(boundSocket(port));
    auto e = engine(pad, dir.path, port);
    int from = 0;
    const SOCKET s = boundSocket(from);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(port));
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int sent = 0;
    const auto send = [&](const char *app, const char *name) {
        const std::string message = std::string("{\"app\":\"") + app + "\",\"hook_event_name\":\"" + name +
                                    "\",\"session_id\":\"s\"}";
        sendto(s, message.data(), static_cast<int>(message.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
        if (++sent % 20 == 0) Sleep(2);  // or the socket itself loses them
    };
    pad->slow = 400;  // the engine thread is busy for about five seconds
    e->preview(Status::Running);
    Sleep(100);
    for (int i = 0; i < 1500; i++) send("claude", "SessionEnd");
    send("codex", "UserPromptSubmit");  // finds the queue full
    Sleep(200);
    closesocket(s);
    pad->slow = 0;
    e->sleep();  // never dropped, and ahead of the events
    CHECK(pad->port.records == own);
    CHECK(e->stop());  // which works through what is waiting
    CHECK(e->snapshot().secondsSinceHeard.count("claude") == 1);
    CHECK(e->snapshot().secondsSinceHeard.count("codex") == 0);
}

// The keys.

TEST(engine_opens_nothing_for_the_keys_by_default) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    e->deviceChanged();
    e->setConfig({});
    Sleep(500);
    e->sleep();
    e->wake();
    Sleep(200);
    e->endingSession();
    CHECK(e->stop());
    CHECK(pad->connects == 0);
    CHECK(e->snapshot().keysTaken == 0);
    CHECK(!e->snapshot().keysProblem);
    CHECK(!fs::exists(dir.path / L"keys.json"));
}

TEST(engine_lends_keys_for_the_chosen_actions_and_gives_them_back) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.keys;
    auto e = engine(pad, dir.path);
    e->setConfig(suggested());
    REQUIRE(taken(*e, kThree));
    CHECK(e->snapshot().keys == findLayout("sessions")->keys);
    CHECK(assigned(dir.path));
    e->setConfig({});  // every action removed
    REQUIRE(taken(*e, 0));
    CHECK(!assigned(dir.path));
    e->setConfig(suggested());
    REQUIRE(taken(*e, kThree));
    CHECK(e->stop());
    CHECK(!e->snapshot().keysNews);
    CHECK(pad->port.keys == own);
    CHECK(!assigned(dir.path));
    CHECK(e->snapshot().keysTaken == 0);
}

TEST(engine_lends_keys_from_the_stored_configuration) {
    TempDir dir;
    saveConfig(dir.path, suggested());
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    CHECK(taken(*e, kThree));
}

TEST(engine_gives_the_keys_back_for_sleep_and_lends_them_on_wake) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.keys;
    auto e = engine(pad, dir.path);
    e->setConfig(suggested());
    REQUIRE(taken(*e, kThree));
    e->sleep();
    CHECK(pad->port.keys == own);
    CHECK(e->snapshot().keysTaken == 0);
    CHECK(!assigned(dir.path));
    e->deviceChanged();
    e->setConfig(suggested());
    Sleep(1300);
    CHECK(e->snapshot().keysTaken == 0);  // nothing until it wakes
    e->wake();
    CHECK(taken(*e, kThree));
}

TEST(engine_gives_the_keys_back_at_sign_out_and_stays_quiet) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.keys;
    auto e = engine(pad, dir.path);
    e->setConfig(suggested());
    REQUIRE(taken(*e, kThree));
    e->endingSession();
    CHECK(pad->port.keys == own);
    CHECK(!assigned(dir.path));
    e->deviceChanged();
    Config other = suggested();
    other.keys.left.action = "copy";
    e->setConfig(other);
    e->wake();
    Sleep(1300);
    CHECK(e->snapshot().keysTaken == 0);
}

TEST(engine_gives_back_the_keys_of_one_that_was_killed) {
    for (const bool stillWanted : {false, true}) {
        TempDir dir;
        auto pad = std::make_shared<Pad>();
        const auto own = pad->port.keys;
        // What a killed one leaves: neutral keys on the keypad, and the user's own on file.
        KeypadKeys(dir.path).apply(pad->port, wishesFor(findLayout("sessions")->keys));
        REQUIRE(pad->port.keys != own);
        if (stillWanted) saveConfig(dir.path, suggested());
        auto e = engine(pad, dir.path);
        if (stillWanted) CHECK(taken(*e, kThree));
        else CHECK(within(2, [&] { return !assigned(dir.path); }));
        CHECK(e->stop());
        CHECK(e->snapshot().keysNews.has_value());
        CHECK(pad->port.keys == own);
    }
}

TEST(engine_restores_the_lights_though_the_keys_fail_and_the_reverse) {
    for (const bool lightsFail : {false, true}) {
        TempDir dir;
        auto pad = std::make_shared<Pad>();
        const auto lights = pad->port.records;
        const auto keys = pad->port.keys;
        auto e = engine(pad, dir.path);
        e->setConfig(suggested());
        REQUIRE(taken(*e, kThree));
        e->preview(Status::Running);
        REQUIRE(shown(*e, Status::Running));
        (lightsFail ? pad->lightsFail : pad->keysFail) = true;
        CHECK(!e->stop());
        CHECK((pad->port.records == lights) == !lightsFail);
        CHECK((pad->port.keys == keys) == lightsFail);
        CHECK(e->snapshot().keysTaken == 0);
        CHECK(e->snapshot().keysProblem.has_value() == !lightsFail);
        CHECK(assigned(dir.path) == !lightsFail);
    }
}

TEST(engine_pausing_the_lights_leaves_the_keys) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    e->setConfig(suggested());
    REQUIRE(taken(*e, kThree));
    e->setPaused(true);
    REQUIRE(within(2, [&] { return e->snapshot().paused; }));
    e->deviceChanged();
    Sleep(500);
    CHECK(e->snapshot().keysTaken == kThree);
}

TEST(engine_notices_a_keypad_that_goes_and_comes_back) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.keys;
    auto e = engine(pad, dir.path);
    e->setConfig(suggested());
    REQUIRE(taken(*e, kThree));
    pad->gone = true;
    e->deviceChanged();
    REQUIRE(taken(*e, 0, 1));
    CHECK(e->snapshot().keysProblem == "No FiiO KB1 found.");
    CHECK(!e->snapshot().problem);
    pad->port.keys = own;  // nothing touches the port while it is gone; a replug brings these back
    pad->gone = false;
    e->deviceChanged();
    REQUIRE(taken(*e, kThree, 3));
    CHECK(!e->snapshot().keysProblem);
    CHECK(pad->port.keys != own);
}

TEST(engine_looks_again_soon_after_a_change_that_came_too_early) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    pad->gone = true;
    e->setConfig(suggested());
    REQUIRE(within(2, [&] { return e->snapshot().keysProblem.has_value(); }));
    e->deviceChanged();
    Sleep(500);
    pad->gone = false;  // ready only after Windows has said so
    CHECK(taken(*e, kThree, 3));
}

TEST(engine_uses_keys_the_user_set_and_writes_nothing) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    for (int key = 0; key < kKeys; key++) pad->port.keys[key] = neutral(key, pad->port.keys[key]);
    const auto own = pad->port.keys;
    auto e = engine(pad, dir.path);
    e->setConfig(suggested());
    CHECK(taken(*e, (1u << kKeys) - 1));
    CHECK(e->stop());
    CHECK(pad->port.keys == own);
    CHECK(pad->keyWrites == 0);
}

TEST(engine_does_not_read_the_keys_without_a_pause) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    auto e = engine(pad, dir.path);
    e->setConfig(suggested());
    REQUIRE(taken(*e, kThree));
    const int before = pad->keyReads;
    Sleep(2500);
    CHECK(pad->keyReads == before);
    for (int i = 0; i < 20; i++) e->deviceChanged();  // Windows says it many times over
    Sleep(600);
    CHECK(pad->keyReads > before);
    CHECK(pad->keyReads <= before + 3 * 2 * kKeys);
}

TEST(engine_lists_the_sessions_and_clears_the_finished) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    int port = 0;
    closesocket(boundSocket(port));
    auto e = engine(pad, dir.path, port);
    int from = 0;
    const SOCKET s = boundSocket(from);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(port));
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (const char *name : {"UserPromptSubmit", "Stop"}) {
        const std::string message = std::string("{\"app\":\"claude\",\"hook_event_name\":\"") + name +
                                    "\",\"session_id\":\"s\"}";
        sendto(s, message.data(), static_cast<int>(message.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
    }
    closesocket(s);
    REQUIRE(shown(*e, Status::Done));
    const auto sessions = e->snapshot().sessions;
    REQUIRE(sessions.size() == 1);
    CHECK(sessions[0].tool == "claude" && sessions[0].session == "s" && sessions[0].status == Status::Done);
    e->clearFinished();
    CHECK(shown(*e, Status::Idle));
    CHECK(e->snapshot().sessions.empty());
}

// What the keypad sends by itself depends on the app in front.

namespace {

constexpr int kMiddle = static_cast<int>(Control::Middle);
constexpr KeypadKey kRightCtrl{kKeyboardMode, 0x10}, kSpace{kKeyboardMode, 0, 0x2C};

struct Room {
    TempDir dir;
    std::shared_ptr<Pad> pad = std::make_shared<Pad>();
    std::shared_ptr<Around> around = std::make_shared<Around>();
    const std::array<Record, kKeys> own = pad->port.keys;
    std::unique_ptr<Engine> e;

    explicit Room(const char *front = "") {
        around->inFront = front;
        e = engine(pad, dir.path, 0, around);
        e->setConfig(suggested());
        REQUIRE(taken(*e, kThree));
    }
    void go(const char *front) {
        {
            const std::lock_guard lock(around->mutex);
            around->inFront = front;
        }
        e->frontChanged();
    }
    Record middle() const {
        const std::lock_guard lock(pad->mutex);
        return pad->port.keys[kMiddle];
    }
    bool gives(const KeypadKey &key, double seconds = 0.15) const {
        return within(seconds, [&] { return sends(middle(), key); });
    }
};

}  // namespace

TEST(engine_lends_the_real_key_as_soon_as_its_app_is_in_front) {
    Room r;
    CHECK(sends(r.middle(), neutralKey(kMiddle)));
    for (int i = 0; i < 3; i++) {
        Sleep(50);  // what was written last is read once more
        const int reads = r.pad->keyReads, writes = r.pad->keyWrites;
        r.go("claude");
        CHECK(r.gives(kRightCtrl));
        Sleep(50);
        CHECK(r.pad->keyWrites == writes + 1 && r.pad->keyReads == reads + 3);  // the middle key alone
        r.go(i ? "codex" : "");
        CHECK(r.gives(neutralKey(kMiddle)));
        r.go("terminal");
        CHECK(r.gives(kSpace));
        r.go("");
        CHECK(r.gives(neutralKey(kMiddle)));
    }
    CHECK(r.e->snapshot().keysTaken == kThree);
    r.go("claude");
    REQUIRE(r.gives(kRightCtrl));
    CHECK(r.e->stop());
    CHECK(r.pad->port.keys == r.own);
}

TEST(engine_lends_it_to_each_control_that_dictates_the_dial_as_well) {
    Room r;
    const int press = static_cast<int>(Control::Press);
    Config config = suggested();
    config.keys.press.action = "ai-dictate";
    r.e->setConfig(config);
    REQUIRE(within(2, [&] { return r.e->snapshot().keysTaken == (kThree | 1u << press); }));
    const auto both = [&](const KeypadKey &middle, const KeypadKey &dial) {
        return within(0.15, [&] {
            const std::lock_guard lock(r.pad->mutex);
            return sends(r.pad->port.keys[kMiddle], middle) && sends(r.pad->port.keys[press], dial);
        });
    };
    r.go("claude");
    CHECK(both(kRightCtrl, kRightCtrl));
    r.go("");
    CHECK(both(neutralKey(kMiddle), neutralKey(press)));
    CHECK(r.e->stop());
    CHECK(r.pad->port.keys == r.own);
}

TEST(engine_starts_with_the_app_that_is_in_front) {
    Room r("claude");
    CHECK(sends(r.middle(), kRightCtrl));
}

TEST(engine_does_nothing_for_a_change_that_alters_nothing) {
    Room r;
    Sleep(50);
    const int reads = r.pad->keyReads, writes = r.pad->keyWrites;
    for (const char *front : {"codex", "", "codex", ""}) {
        r.go(front);
        Sleep(50);
    }
    CHECK(r.pad->keyReads == reads && r.pad->keyWrites == writes);
}

TEST(engine_ends_with_the_app_that_came_last) {
    Room r;
    r.pad->slowKeys = 20;  // so that changes come during a write
    for (int i = 0; i < 10; i++) {
        r.go(i % 2 ? "claude" : "terminal");
        Sleep(15);
    }
    CHECK(r.gives(kRightCtrl, 1));
    Sleep(300);
    CHECK(sends(r.middle(), kRightCtrl));
    r.go("claude");
    r.go("");
    CHECK(r.gives(neutralKey(kMiddle), 1));
}

TEST(engine_finds_a_change_of_apps_that_nobody_told_of) {
    Room r;
    {
        const std::lock_guard lock(r.around->mutex);
        r.around->inFront = "claude";
    }
    CHECK(r.gives(kRightCtrl, 2));
}

TEST(engine_waits_for_a_key_that_is_down_but_two_seconds_at_most) {
    Room r("claude");
    r.around->hold({kRightCtrl});
    r.go("");
    Sleep(300);
    CHECK(sends(r.middle(), kRightCtrl));
    r.around->hold({});
    CHECK(r.gives(neutralKey(kMiddle)));
    CHECK(r.around->wasLetGo().empty());

    r.around->hold({neutralKey(kMiddle)});  // the press that brings the app forward
    r.go("claude");
    Sleep(300);
    CHECK(sends(r.middle(), neutralKey(kMiddle)));
    r.around->hold({});
    CHECK(r.gives(kRightCtrl));

    r.around->hold({kRightCtrl});  // and one that never comes up
    const ULONGLONG from = GetTickCount64();
    r.go("");
    CHECK(r.gives(neutralKey(kMiddle), 3));
    const ULONGLONG took = GetTickCount64() - from;
    CHECK(took > 1800 && took < 2500);
    CHECK(within(1, [&] { return r.around->wasLetGo() == std::vector{kRightCtrl}; }));
}

// A program lets go of it 0.4 s into the hold, so Windows shows nothing of the rest.
TEST(engine_takes_no_key_that_is_up_for_one_let_go) {
    Room r("claude");
    r.around->hold({});  // though the user still holds it
    r.go("codex");
    CHECK(r.gives(neutralKey(kMiddle)));
    r.go("claude");
    CHECK(r.gives(kRightCtrl));
    CHECK(r.around->wasLetGo().empty());
    CHECK(r.e->snapshot().keysTaken == kThree && !r.e->snapshot().keysProblem);
}

TEST(engine_leaves_no_lent_key_down_when_it_stops_sleeps_or_loses_the_keypad) {
    for (const char *how : {"stop", "sleep", "sign-out", "unplug"}) {
        Room r("claude");
        r.around->hold({kRightCtrl});
        const std::string way = how;
        if (way == "stop") CHECK(r.e->stop());
        if (way == "sleep") r.e->sleep();
        if (way == "sign-out") r.e->endingSession();
        if (way == "unplug") {
            r.pad->gone = true;
            r.e->deviceChanged();
            CHECK(within(2, [&] { return !r.around->wasLetGo().empty(); }));
        } else {
            CHECK(r.pad->port.keys == r.own);
            CHECK(!assigned(r.dir.path));
        }
        CHECK(r.around->wasLetGo() == std::vector{kRightCtrl});
    }
}

TEST(engine_lets_go_of_a_lent_key_once_Windows_takes_it) {
    for (const bool asleep : {false, true}) {
        Room r("claude");
        r.around->hold({kRightCtrl});
        r.around->setDeaf(true);
        if (asleep) r.e->sleep();
        else r.go("");
        CHECK(within(1, [&] { return !sends(r.middle(), kRightCtrl); }));
        CHECK(r.around->wasLetGo().empty());
        r.around->setDeaf(false);
        CHECK(within(2, [&] { return r.around->wasLetGo() == std::vector{kRightCtrl}; }));
    }
}

TEST(engine_lets_go_of_the_keys_that_the_keypad_holds_by_itself) {
    Room r("claude");
    r.around->hold({kRightCtrl, neutralKey(kMiddle)});
    r.e->letGoOfLent();
    CHECK(r.around->wasLetGo() == std::vector{kRightCtrl});  // the other is how a hold is known
    r.go("terminal");
    REQUIRE(r.gives(kSpace));
    r.around->hold({kRightCtrl});  // no longer the keypad's
    REQUIRE(within(1, [&] {
        const auto lent = r.e->snapshot().lent;  // the media keys of the dial too
        return std::ranges::find(lent, kSpace) != lent.end() && std::ranges::find(lent, kRightCtrl) == lent.end();
    }));
    r.e->letGoOfLent();
    CHECK(r.around->wasLetGo().size() == 1);
}

TEST(engine_knows_the_app_that_the_keypad_last_dictated_in) {
    Room r;
    CHECK(!r.e->snapshot().lentTo.first);
    r.go("claude");
    REQUIRE(r.gives(kRightCtrl));
    CHECK(within(1, [&] { return r.e->snapshot().lentTo.first == findTool("claude"); }));
    const double at = r.e->snapshot().lentTo.second;
    CHECK(at > 0 && at <= static_cast<double>(GetTickCount64()) / 1000.0);
    r.go("terminal");  // where most keys that are typed have nothing to do with it
    REQUIRE(r.gives(kSpace));
    r.go("codex");
    REQUIRE(r.gives(neutralKey(kMiddle)));
    CHECK(r.e->snapshot().lentTo.first == findTool("claude"));
}

TEST(engine_has_every_key_that_is_only_to_be_seen_come_to_Tapalight) {
    Room r;
    const int left = static_cast<int>(Control::Left), press = static_cast<int>(Control::Press);
    Config config;
    config.keys.left.action = "enter";
    config.keys.press.action = "media-mute";  // its own
    r.e->setConfig(config);
    REQUIRE(taken(*r.e, 0));
    const auto sent = [&](const KeypadKey &key) {
        return within(1, [&] {
            const std::lock_guard lock(r.pad->mutex);
            return sends(r.pad->port.keys[left], key);
        });
    };
    CHECK(sent({kKeyboardMode, 0, 0x28}));
    r.e->setWatching(true);
    CHECK(sent(neutralKey(left)));
    CHECK(taken(*r.e, 1u << left));
    CHECK(r.pad->port.keys[press] == r.own[press]);
    r.e->setWatching(false);
    CHECK(sent({kKeyboardMode, 0, 0x28}));
    CHECK(taken(*r.e, 0));
}

TEST(engine_has_the_dial_come_to_Tapalight_while_the_list_is_open) {
    const int press = static_cast<int>(Control::Press), left = static_cast<int>(Control::TurnLeft),
              right = static_cast<int>(Control::TurnRight);
    const unsigned dial = 1u << press | 1u << left | 1u << right;
    // Its own function, that of another key, and the key that the app in front dictates with.
    for (const std::string action : {"media-mute", "media-play", "ai-dictate"}) {
        Room r("claude");
        const auto sent = [&](int key) {
            const std::lock_guard lock(r.pad->mutex);
            return r.pad->port.keys[key];
        };
        Config config;
        config.keys.left.action = "copy";
        config.keys.press.action = action;
        config.keys.turn.action = action == "media-mute" ? "volume" : "tabs";
        const unsigned usual = action == "ai-dictate" ? 1u << press : 0;
        r.e->setConfig(config);
        REQUIRE(taken(*r.e, usual));
        const Record before[] = {sent(press), sent(left), sent(right)};
        r.e->setPicking(true);
        CHECK(taken(*r.e, dial));  // and Copy is still the keypad's to send
        for (const int key : {press, left, right}) CHECK(sends(sent(key), neutralKey(key)));
        r.e->setPicking(false);
        CHECK(taken(*r.e, usual));
        CHECK(sent(press) == before[0]);
        CHECK(sent(left) == before[1]);
        CHECK(sent(right) == before[2]);
        r.e->setPicking(true);
        REQUIRE(taken(*r.e, dial));
        CHECK(r.e->stop());
        CHECK(r.pad->port.keys == r.own);
    }
}

TEST(engine_leaves_a_dial_that_keeps_its_own_function_alone_while_the_list_is_open) {
    Room r;
    Config config;
    config.keys.left.action = "ai-choose";
    r.e->setConfig(config);
    REQUIRE(taken(*r.e, 1u << static_cast<int>(Control::Left)));
    r.e->setPicking(true);
    Sleep(200);
    CHECK(r.e->snapshot().keysTaken == 1u << static_cast<int>(Control::Left));
    for (const Control key : {Control::Press, Control::TurnLeft, Control::TurnRight})
        CHECK(r.pad->port.keys[static_cast<int>(key)] == r.own[static_cast<int>(key)]);
}

TEST(engine_lends_nothing_for_an_app_in_front_while_it_sleeps) {
    Room r;
    r.e->sleep();
    r.go("claude");
    Sleep(200);
    CHECK(r.pad->port.keys == r.own);
    r.e->wake();
    CHECK(r.gives(kRightCtrl, 2));
}

TEST(engine_gives_back_a_shortcut_that_a_killed_one_had_lent) {
    TempDir dir;
    auto pad = std::make_shared<Pad>();
    const auto own = pad->port.keys;
    KeyWishes wishes{};
    wishes[kMiddle] = {{neutralKey(kMiddle), kRightCtrl}, kRightCtrl, true};
    KeypadKeys(dir.path).apply(pad->port, wishes);
    REQUIRE(pad->port.keys != own);
    auto e = engine(pad, dir.path);
    CHECK(within(2, [&] { return !assigned(dir.path); }));
    CHECK(e->stop());
    CHECK(pad->port.keys == own);
}

TEST(engine_leaves_the_neutral_key_to_a_dictation_that_is_under_way) {
    Room r;
    r.around->hold({neutralKey(kMiddle)});
    r.e->setHolding(kMiddle);
    r.go("terminal");
    CHECK(!r.gives(kSpace, 2.5));
    r.around->hold({});
    r.e->setHolding(-1);
    CHECK(r.gives(kSpace));
}

TEST(engine_never_overwrites_a_key_set_by_someone_while_one_is_lent) {
    Room r("claude");
    Record theirs = r.own[kMiddle];
    theirs[0x14] = 8;
    {
        const std::lock_guard lock(r.pad->mutex);
        r.pad->port.keys[kMiddle] = theirs;
    }
    r.go("codex");
    CHECK(within(1, [&] { return r.e->snapshot().keysProblem.has_value(); }));
    r.go("claude");
    Sleep(200);
    CHECK(r.middle() == theirs);
    CHECK(r.e->stop());
    CHECK(r.pad->port.keys[kMiddle] == theirs);
}

TEST(engine_has_the_keypad_send_what_is_a_plain_key_in_every_app) {
    Room r;
    const int left = static_cast<int>(Control::Left);
    Config config;
    config.keys.left.action = "undo";
    config.keys.press.action = "media-mute";  // its own
    r.e->setConfig(config);
    const auto gives = [&](uint8_t code) {
        return within(2, [&] {
            const std::lock_guard lock(r.pad->mutex);
            return sends(r.pad->port.keys[left], {kKeyboardMode, 1, code});
        });
    };
    CHECK(gives(0x1D));
    CHECK(within(1, [&] { return r.e->snapshot().keysTaken == 0u; }));  // nothing for Tapalight to hear
    Sleep(50);
    const int reads = r.pad->keyReads, writes = r.pad->keyWrites;
    for (const char *front : {"claude", "terminal", "codex", ""}) {
        r.go(front);
        Sleep(50);
    }
    CHECK(r.pad->keyReads == reads && r.pad->keyWrites == writes);
    {
        const std::lock_guard lock(r.around->mutex);
        r.around->french = true;
    }
    CHECK(gives(0x1A));  // Z is elsewhere there
    CHECK(r.pad->keyWrites == writes + 1);
    CHECK(r.e->stop());
    CHECK(r.pad->port.keys == r.own);
}

// Either the keypad sends it, and Tapalight hears nothing, or the reverse.
TEST(engine_never_has_an_action_done_twice) {
    Room r;
    const int left = static_cast<int>(Control::Left);
    const unsigned bit = 1u << left;
    Config config;
    for (const char *text : {"Ctrl+A", "Ctrl+A+B", "Ctrl+A", "F13", "Space"}) {
        config.keys.left = {"shortcut", text, ""};
        r.e->setConfig(config);
        const bool ours = std::string(text) == "Ctrl+A+B" || std::string(text) == "F13";
        CHECK(within(2, [&] {
            const std::lock_guard lock(r.pad->mutex);
            return sends(r.pad->port.keys[left], neutralKey(left)) == ours;
        }));
        CHECK(within(2, [&] { return r.e->snapshot().keysTaken == (ours ? bit : 0u); }));
    }
    config.keys.left = {"own", "", ""};
    r.e->setConfig(config);
    CHECK(within(2, [&] { return !assigned(r.dir.path); }));
}

TEST(a_request_that_its_tool_answers_itself_is_not_shown_as_yours) {
    const auto pad = std::make_shared<Pad>();
    TempDir dir;
    int port = 0;
    closesocket(boundSocket(port));
    std::atomic<int> asked = 0;
    auto e = engine(pad, dir.path, port, std::make_shared<Around>(), [&](const Tool &tool) {
        ++asked;
        return tool.hook->id == "codex";
    });
    int from = 0;
    const SOCKET s = boundSocket(from);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(port));
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const auto send = [&](const std::string &app, const std::string &name) {
        const std::string message = "{\"app\":\"" + app + "\",\"hook_event_name\":\"" + name + "\",\"session_id\":\"s\"}";
        sendto(s, message.data(), static_cast<int>(message.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
    };
    send("codex", "UserPromptSubmit");
    REQUIRE(shown(*e, Status::Running));
    CHECK(asked == 0);  // only a request is worth reading a file for
    send("codex", "PermissionRequest");
    REQUIRE(within(2, [&] { return asked == 1; }));
    CHECK(!within(0.3, [&] { return e->snapshot().shown == Status::Attention; }));
    send("claude", "PermissionRequest");
    CHECK(shown(*e, Status::Attention));
    closesocket(s);
}

namespace {

// An engine that is told of requests for permission, with an app in front.
struct Asked {
    TempDir dir;
    std::shared_ptr<Around> around = std::make_shared<Around>();
    int port = 0;
    std::unique_ptr<Engine> e;

    Asked(const char *front, AlertWhen when, std::shared_ptr<Pad> pad = std::make_shared<Pad>()) {
        closesocket(boundSocket(port));
        around->inFront = front;
        e = engine(pad, dir.path, port, around);
        Config config;
        config.alert = when;
        e->setConfig(config);
    }
    void send(const char *event, const char *session, const char *host = "") const {
        int from = 0;
        const SOCKET s = boundSocket(from);
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(static_cast<u_short>(port));
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        const std::string message = std::string("{\"app\":\"claude\",\"hook_event_name\":\"") + event +
                                    "\",\"tool_name\":\"Bash\",\"session_id\":\"" + session + "\"" +
                                    (*host ? std::string(",\"host\":\"") + host + "\"" : "") + "}";
        sendto(s, message.data(), static_cast<int>(message.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
        closesocket(s);
    }
    std::vector<std::string> told(double seconds = 7) const {
        std::vector<std::string> all;
        within(seconds, [&] {
            for (const SessionInfo &session : e->takeAlerts()) all.push_back(session.session);
            return !all.empty();
        });
        return all;
    }
};

}  // namespace

TEST(engine_makes_the_new_choice_available_before_the_dial_pulses) {
    auto pad = std::make_shared<Pad>();
    std::atomic<Engine *> current = nullptr;
    std::atomic<int> rows = -1;
    pad->dialWritten = [&](const Record &record) {
        if (shows(record, Looks{}.attention))
            if (Engine *e = current.load()) rows = static_cast<int>(e->snapshot().sessions.size());
    };
    Asked a("", AlertWhen::Off, pad);
    current = a.e.get();
    Config config;
    config.keys.press.action = "ai-review-waiting";
    a.e->setConfig(config);
    REQUIRE(taken(*a.e, 1u << static_cast<int>(Control::Press)));
    a.send("PermissionRequest", "one", "local_1");
    REQUIRE(shown(*a.e, Status::Attention));
    CHECK(rows == -1);  // steady, for one direct link
    a.send("PermissionRequest", "two", "local_2");
    REQUIRE(within(2, [&] { return rows >= 0; }));
    CHECK(rows == 2);
}

TEST(engine_alerts_once_when_a_chat_has_waited) {
    const Asked a("", AlertWhen::Away);
    a.send("PermissionRequest", "s");
    CHECK(a.told(4).empty());
    CHECK(a.told(4) == std::vector<std::string>{"s"});
    CHECK(a.told(1.5).empty());
}

TEST(engine_keeps_no_alert_for_a_wait_that_has_ended) {
    const Asked a("", AlertWhen::Always);
    a.send("PermissionRequest", "s");
    REQUIRE(shown(*a.e, Status::Attention));
    Sleep(6500);  // nobody takes it, as while there is no icon to say it from
    a.send("Stop", "s");
    REQUIRE(shown(*a.e, Status::Done));
    CHECK(a.e->takeAlerts().empty());
}

TEST(engine_alerts_nobody_while_paused) {
    const Asked a("", AlertWhen::Always);
    a.e->setPaused(true);
    a.send("PermissionRequest", "s");
    CHECK(a.told().empty());
}

TEST(engine_takes_a_terminal_or_editor_in_front_for_a_chat_that_may_be_in_it) {
    for (const char *front : {"terminal", "editor"}) {
        const Asked a(front, AlertWhen::Away);
        a.send("PermissionRequest", "maybe");
        a.send("PermissionRequest", "in-its-app", "local_1");
        CHECK(a.told() == std::vector<std::string>{"in-its-app"});
    }
}

TEST(engine_alerts_nobody_of_a_chat_whose_app_is_in_front) {
    const Asked a("claude", AlertWhen::Away);
    a.send("PermissionRequest", "s", "local_1");
    CHECK(a.told().empty());
}
