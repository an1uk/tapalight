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

TEST(The_dial_can_change_mode_without_a_change_of_status_and_all_four_are_restored) {
    Rig r;
    r.c.tick(0, DialLight::Pulse);
    CHECK(r.ownLighting());
    r.event("PermissionRequest", 1);
    r.c.tick(1, DialLight::Solid);
    Look steady = kAttention;
    steady.mode = kStaticMode;
    for (int led = 0; led < kLeds; led++)
        CHECK(shows(r.keypad.records[led], led == 3 ? steady : kAttention));
    r.c.tick(2, DialLight::Pulse);
    CHECK(r.showing(kAttention));
    r.c.tick(3, DialLight::Solid);
    CHECK(shows(r.keypad.records[3], steady));
    r.c.setPaused(true);
    r.c.tick(4, DialLight::Solid);
    CHECK(r.ownLighting());
    r.c.setPaused(false);
    r.c.tick(5, DialLight::Solid);
    REQUIRE(shows(r.keypad.records[3], steady));
    LightingStore store(r.dir.path);
    KeypadLights lights(store);
    lights.apply(r.keypad, std::nullopt);  // even a new process knows what was written to the dial
    CHECK(r.ownLighting());
}

TEST(dictation_is_local_to_the_mapped_control_and_can_light_it_even_at_idle) {
    Rig r;
    r.c.tick(1, DialLight::Normal, {1, Voice::Ready});
    CHECK(shows(r.keypad.records[1], {kStaticMode, 0, 255, 255}));
    for (int led : {0, 2, 3}) CHECK(r.keypad.records[led] == r.own[led]);
    CHECK(r.lights.painted() && r.c.shown() == Status::Idle);
    r.c.tick(2, DialLight::Normal, {1, Voice::Active});
    CHECK(shows(r.keypad.records[1], {kPulseMode, 0, 255, 255}));
    r.c.tick(3);
    CHECK(!r.lights.painted() && r.ownLighting());
    r.event("UserPromptSubmit", 4);
    r.c.tick(4, DialLight::Pulse, {2, Voice::Return});
    CHECK(shows(r.keypad.records[2], {kStaticMode, 255, 128, 0}));
    CHECK(shows(r.keypad.records[1], kRunning) && shows(r.keypad.records[0], kRunning));
    CHECK(shows(r.keypad.records[3], {kPulseMode, 0, 0, 255}));
    LightingStore store(r.dir.path);
    KeypadLights(store).apply(r.keypad, std::nullopt);
    CHECK(r.ownLighting());
}

TEST(a_timed_pause_restores_all_lights_then_resumes_the_current_status_and_can_be_cancelled) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1, DialLight::Normal, {1, Voice::Active});
    r.c.pauseUntil(901);
    r.c.tick(2, DialLight::Normal, {1, Voice::Active});
    CHECK(r.ownLighting() && r.c.resumeAt() == 901);
    r.event("PermissionRequest", 896);
    r.c.tick(900.99);
    CHECK(r.ownLighting() && r.c.paused());
    r.c.tick(901);
    CHECK(!r.c.paused() && !r.c.resumeAt() && r.showing(kAttention));
    r.c.pauseUntil(950);
    r.c.setPaused(false);
    r.c.tick(902);
    CHECK(!r.c.resumeAt() && r.showing(kAttention));
    r.c.pauseUntil(950);
    r.c.setPaused(true);
    r.c.tick(951);
    CHECK(r.c.paused() && !r.c.resumeAt() && r.ownLighting());
}

TEST(dictation_yields_to_preview_and_the_status_sweep_resumes_after_release) {
    Rig r;
    Looks looks;
    looks.running.mode = kPulseMode;
    looks.running.sweep = kSweepBack;
    r.c.setLooks(looks);
    r.event("UserPromptSubmit", 1);
    r.c.tick(1);
    r.c.tick(2, DialLight::Normal, {1, Voice::Active});
    CHECK(shows(r.keypad.records[1], {kPulseMode, 0, 255, 255}));
    CHECK(shows(r.keypad.records[2], plain(looks.running)));
    CHECK(r.c.due() > 1000);
    r.c.preview(Status::Done, 3);
    r.c.tick(3, DialLight::Normal, {1, Voice::Active});
    CHECK(r.showing(kDone));
    r.c.tick(6, DialLight::Normal, {1, Voice::Active});
    CHECK(shows(r.keypad.records[1], {kPulseMode, 0, 255, 255}));
    r.c.tick(7);
    CHECK(r.c.due() == 7 && r.showing(kUnlit));
    CHECK(r.c.restore() && r.ownLighting());
}

TEST(Previews_and_sweeps_keep_their_dial_light) {
    Rig r;
    r.event("UserPromptSubmit", 1);
    r.c.tick(1, DialLight::Pulse);
    CHECK(r.keypad.records[3][0x10] == kPulseMode);
    r.c.preview(Status::Running, 2);
    r.c.tick(2, DialLight::Pulse);
    CHECK(r.showing(kRunning));
    r.c.tick(2 + Controller::kPreview, DialLight::Pulse);
    CHECK(r.keypad.records[3][0x10] == kPulseMode);
    Looks looks;
    looks.running.mode = kPulseMode;
    looks.running.sweep = kSweep;
    r.c.setLooks(looks);
    for (int t = 10; t <= 15; t++) r.c.tick(t, t % 2 ? DialLight::Pulse : DialLight::Solid);
    CHECK(r.showing(looks.running));
    CHECK(r.c.restore());
    CHECK(r.ownLighting());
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

TEST(Multi_agent_paints_independent_status_colours_until_preview_pause_or_idle) {
    Rig r;
    Looks looks;
    looks.running = {kPulseMode, 33, 44, 55, kSweepBack};
    looks.done = {kStaticMode, 12, 23, 34};
    r.c.setLooks(looks);
    r.event("UserPromptSubmit", 1, "one");
    r.event("Stop", 2, "two");
    const ChatLights first{Status::Running, Status::Done, Status::Idle};
    r.c.tick(2, DialLight::Normal, {}, first);
    CHECK(r.c.shown() == Status::Done);
    CHECK(shows(r.keypad.records[2], plain(looks.running)) && shows(r.keypad.records[1], looks.done));
    CHECK(shows(r.keypad.records[0], kFailed) && shows(r.keypad.records[3], kUnlit));
    r.c.preview(Status::Failed, 3);
    r.c.tick(3, DialLight::Normal, {}, first);
    CHECK(r.showing(kFailed));
    r.event("PermissionRequest", 4, "three");
    const ChatLights more{Status::Running, Status::Done, Status::Attention};
    r.c.tick(4, DialLight::Normal, {}, more);
    CHECK(r.c.shown() == Status::Attention && shows(r.keypad.records[3], kAttention));
    r.c.setPaused(true);
    r.c.tick(5, DialLight::Normal, {}, more);
    CHECK(r.ownLighting());
    r.c.setPaused(false);
    r.c.tick(6, DialLight::Normal, {}, more);
    CHECK(shows(r.keypad.records[1], looks.done) && shows(r.keypad.records[3], kAttention));
    r.c.tick(7);
    CHECK(r.showing(kAttention));
    r.c.tick(8, DialLight::Normal, {}, more);
    CHECK(r.c.restore() && r.ownLighting());
    r.c.tick(9, DialLight::Normal, {}, more);
    r.board.forget("claude");
    r.c.tick(10, DialLight::Normal, {}, ChatLights{});
    CHECK(r.ownLighting());
}
