// The controller: when the keypad is painted and restored, retries, previews and quiet times.
#include <memory>
#include <string>

#include "check.h"
#include "core/controller.h"
#include "temp.h"

using namespace tl;

namespace {

// The keypad outlives every connection to it, so the controller is handed one of these.
struct Cable : LedPort {
    SimulatedPort &keypad;
    const bool &pulled;
    Cable(SimulatedPort &to, const bool &out) : keypad(to), pulled(out) {}
    Record read(int led) override {
        if (pulled) throw PortError("unplugged");
        return keypad.read(led);
    }
    void write(int led, const Record &record, const Record &original) override {
        if (pulled) throw PortError("unplugged");
        keypad.write(led, record, original);
    }
    Record readKey(int key) override {
        if (pulled) throw PortError("unplugged");
        return keypad.readKey(key);
    }
    void writeKey(int key, const Record &record, const Record &original,
                  const std::optional<KeypadKey> &lent) override {
        if (pulled) throw PortError("unplugged");
        keypad.writeKey(key, record, original, lent);
    }
};

struct Rig {
    TempDir dir;
    StatusBoard board;
    SimulatedPort keypad;
    const decltype(SimulatedPort::records) own = keypad.records;
    LightingStore store{dir.path};
    KeypadLights lights{store};
    int connects = 0;
    bool unplugged = false;  // no new connection can be made
    bool pulled = false;     // nor does an open one work
    Controller c{board, lights, [this]() -> std::unique_ptr<LedPort> {
        ++connects;
        if (unplugged || pulled) throw PortError("no keypad");
        return std::make_unique<Cable>(keypad, pulled);
    }};

    void event(const char *name, double now, const char *session = "s") {
        Event e;
        e.tool = "claude";
        e.name = name;
        e.session = session;
        e.turn = "t";
        board.handle(e, now);
    }

    bool showing(Look look) const {
        for (const Record &r : keypad.records)
            if (!shows(r, look)) return false;
        return true;
    }
    bool ownLighting() const { return keypad.records == own; }
};

const Look kRunning = Looks{}.running, kDone = Looks{}.done, kFailed = Looks{}.failed, kAttention = Looks{}.attention;

}  // namespace

// Ported from ControllerTests.cs.

TEST(Status_changes_are_painted_and_idle_restores) {
    Rig r;
    r.c.tick(1);
    CHECK(r.connects == 0);
    r.event("UserPromptSubmit", 2);
    r.c.tick(2);
    CHECK(r.showing(kRunning));
    r.event("Interrupt", 3);
    r.c.tick(3);
    CHECK(r.ownLighting());
}

TEST(Pause_restores_and_resume_repaints) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1);
    r.c.setPaused(true);
    r.c.tick(2);
    CHECK(r.c.paused());
    CHECK(r.ownLighting());
    r.c.setPaused(false);
    r.c.tick(3);
    CHECK(r.showing(kRunning));
}

TEST(A_missing_keypad_is_retried_only_every_recheck_and_repainted) {
    Rig r;
    r.unplugged = true;
    r.event("UserPromptSubmit", 1);
    for (int t = 1; t < 9; t++) r.c.tick(t);
    CHECK(r.connects == 1);
    CHECK(r.c.problem().has_value());
    r.unplugged = false;
    r.c.tick(1 + Controller::kRecheck);
    CHECK(r.showing(kRunning));
    CHECK(!r.c.problem());
}

TEST(A_stale_connection_is_replaced_at_once) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1);
    r.keypad.failOnce = true;
    r.event("Stop", 2);
    r.c.tick(2);
    CHECK(r.connects == 2);
    CHECK(r.showing(kDone));
}

TEST(A_restart_after_a_crash_restores_first) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1);
    StatusBoard board;
    LightingStore store(r.dir.path);
    KeypadLights lights(store);
    Controller next(board, lights, [&]() -> std::unique_ptr<LedPort> { return std::make_unique<Cable>(r.keypad, r.pulled); });
    next.tick(50);
    CHECK(r.ownLighting());
}

TEST(Restore_reports_failure_and_stays_owed) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1);
    r.unplugged = true;
    r.keypad.failOnce = true;
    CHECK(!r.c.restore());
    r.unplugged = false;
    CHECK(r.c.restore());
    CHECK(r.ownLighting());
}

// New in 0.2.

TEST(preview_shows_for_three_seconds_then_the_real_state) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1);
    r.c.preview(Status::Failed, 2);
    r.c.tick(2);
    CHECK(r.showing(kFailed));
    CHECK(r.c.shown() == Status::Failed);
    r.c.tick(4.9);
    CHECK(r.showing(kFailed));
    r.c.tick(5);
    CHECK(r.showing(kRunning));
    CHECK(r.c.shown() == Status::Running);
}

TEST(preview_while_paused_returns_to_own_lighting) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.setPaused(true);
    r.c.tick(1);
    CHECK(r.ownLighting());
    r.c.preview(Status::Done, 2);
    r.c.tick(2);
    CHECK(r.showing(kDone));
    r.c.tick(5);
    CHECK(r.ownLighting());
}

TEST(needs_you_cancels_a_preview) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.preview(Status::Done, 1);
    r.c.tick(1);
    CHECK(r.showing(kDone));
    r.event("PermissionRequest", 2);
    r.c.tick(2);
    CHECK(r.showing(kAttention));
    // and it does not come back once answered, inside the three seconds
    r.event("Interrupt", 2.5);
    r.c.tick(2.5);
    CHECK(r.ownLighting());
}

TEST(no_preview_or_paint_while_suspended_or_quiet) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.suspend();
    r.c.preview(Status::Done, 1);
    r.c.tick(1);
    CHECK(r.connects == 0);
    r.c.resume();
    r.c.tick(2);  // the preview asked for while suspended is not remembered
    CHECK(r.showing(kRunning));

    CHECK(r.c.restore());
    r.c.quietUntil(60);
    r.c.preview(Status::Done, 3);
    r.c.tick(3);
    r.c.tick(59);
    CHECK(r.ownLighting());
    r.c.tick(60);
    CHECK(r.showing(kRunning));

    // A preview under way is dropped, and the real state is back afterwards.
    r.c.preview(Status::Done, 61);
    r.c.tick(61);
    r.c.suspend();
    r.c.resume();
    r.c.tick(62);
    CHECK(r.showing(kRunning));
}

TEST(a_new_look_is_painted_without_a_status_change) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1);
    Looks looks;
    looks.running = {2, 1, 2, 3};
    r.c.setLooks(looks);
    CHECK(r.c.shown() == Status::Running);
    r.c.tick(2);
    CHECK(r.showing(looks.running));
    CHECK(r.c.restore());
    CHECK(r.ownLighting());
}

TEST(unplugged_during_a_preview_keeps_the_restore_owed) {
    Rig r;
    r.c.preview(Status::Done, 1);
    r.c.tick(1);
    CHECK(r.showing(kDone));
    r.pulled = true;
    r.c.tick(4);
    CHECK(r.c.problem().has_value());
    CHECK(r.lights.painted());
    const int tried = r.connects;
    for (int t = 5; t < 14; t++) r.c.tick(t);
    CHECK(r.connects == tried);
    r.pulled = false;
    r.c.tick(4 + Controller::kRecheck);
    CHECK(r.ownLighting());
    CHECK(!r.lights.painted());
    CHECK(!r.c.problem());
}

TEST(the_configured_looks_are_not_trusted_when_the_saved_lighting_is_damaged) {
    for (const bool defaults : {false, true}) {
        Rig r;
        Looks looks;
        if (!defaults) {
            looks.running = {0, 1, 2, 3};
            r.c.setLooks(looks);
        }
        for (Record &record : r.keypad.records) record = paint(record, looks.running);
        const auto before = r.keypad.records;
        put(r.dir.path / L"lighting2.json", "x");
        r.event("UserPromptSubmit", 1);
        r.c.tick(1);
        CHECK(r.keypad.records == before);
        CHECK(r.c.problem().has_value());
    }
}

TEST(an_unwritable_data_folder_is_a_problem_not_an_exception) {
    Rig r;
    put(r.dir.path / L"file", "x");
    LightingStore store(r.dir.path / L"file");
    KeypadLights lights(store);
    Controller c(r.board, lights, [&]() -> std::unique_ptr<LedPort> { return std::make_unique<Cable>(r.keypad, r.pulled); });
    r.event("UserPromptSubmit", 1);
    c.tick(1);
    CHECK(c.problem().has_value());
    CHECK(r.ownLighting());
}

TEST(a_connection_that_fails_with_any_exception_is_a_problem) {
    Rig r;
    Controller c(r.board, r.lights, []() -> std::unique_ptr<LedPort> {
        throw std::filesystem::filesystem_error("broken", std::make_error_code(std::errc::io_error));
    });
    r.event("UserPromptSubmit", 1);
    c.tick(1);
    CHECK(c.problem().has_value());
}

TEST(a_damage_message_that_was_followed_goes_away_at_idle) {
    Rig r;
    for (Record &record : r.keypad.records) record = paint(record, kRunning);
    put(r.dir.path / L"lighting2.json", "x");
    r.c.tick(1);
    r.event("UserPromptSubmit", 2);
    r.c.tick(2);
    r.event("Interrupt", 3);
    r.c.tick(3);
    REQUIRE(r.c.problem().has_value());
    fs::remove(r.dir.path / L"lighting2.json");
    fs::remove(r.dir.path / L"looks.json");
    r.c.tick(3 + Controller::kRecheck);
    CHECK(!r.c.problem());
}

TEST(needs_you_does_not_cancel_a_preview_while_paused) {
    Rig r;
    r.c.setPaused(true);
    r.event("UserPromptSubmit", 1);
    r.event("PermissionRequest", 1);
    r.c.tick(1);
    CHECK(r.ownLighting());
    r.c.preview(Status::Done, 2);
    r.c.tick(2);
    CHECK(r.showing(kDone));
    r.c.tick(2 + Controller::kPreview);
    CHECK(r.ownLighting());
}
