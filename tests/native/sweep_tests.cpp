// Sweeping looks: their records, their place in the settings file, and how the controller writes them one light
// at a time from its clock.
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/config.h"
#include "core/controller.h"
#include "temp.h"

using namespace tl;

namespace {

const Look kSweeping{kPulseMode, 255, 0, 0, kSweep}, kBack{kPulseMode, 0, 255, 0, kSweepBack};
constexpr int kLeft = 2, kMiddle = 1, kRight = 0, kDial = 3;

// A keypad that remembers every write, and the connection to it.
struct Keypad : SimulatedPort {
    std::vector<std::pair<int, Record>> writes;
    bool pulled = false;
    Record read(int led) override {
        if (pulled) throw PortError("unplugged");
        return SimulatedPort::read(led);
    }
    void write(int led, const Record &record, const Record &original) override {
        if (pulled) throw PortError("unplugged");
        SimulatedPort::write(led, record, original);
        writes.emplace_back(led, record);
    }
};

struct Line : LedPort {
    Keypad &keypad;
    explicit Line(Keypad &to) : keypad(to) {}
    Record read(int led) override { return keypad.read(led); }
    void write(int led, const Record &record, const Record &original) override { keypad.write(led, record, original); }
    Record readKey(int key) override { return keypad.readKey(key); }
    void writeKey(int key, const Record &record, const Record &original, const std::optional<KeypadKey> &lent) override {
        keypad.writeKey(key, record, original, lent);
    }
};

struct Rig {
    TempDir dir;
    StatusBoard board;
    Keypad keypad;
    const decltype(SimulatedPort::records) own = keypad.records;
    LightingStore store{dir.path};
    KeypadLights lights{store};
    Controller c{board, lights, [this]() -> std::unique_ptr<LedPort> {
        if (keypad.pulled) throw PortError("no keypad");
        return std::make_unique<Line>(keypad);
    }};

    explicit Rig(Look running) {
        Looks looks;
        looks.running = running;
        c.setLooks(looks);
    }
    void run(double now) {
        Event e;
        e.tool = "claude";
        e.name = "UserPromptSubmit";
        e.session = "s";
        e.turn = "t";
        board.handle(e, now);
    }
    void stop(double now) {
        Event e;
        e.tool = "claude";
        e.name = "Interrupt";
        e.session = "s";
        e.turn = "t";
        board.handle(e, now);
    }
    // Ticks whenever a light is due, until that time. Gives the times of the ticks that wrote something.
    std::vector<double> until(double now, double end) {
        std::vector<double> wrote;
        for (;;) {
            const size_t before = keypad.writes.size();
            c.tick(now);
            if (keypad.writes.size() != before) wrote.push_back(now);
            const double due = c.due();
            if (!(due <= end)) return wrote;
            now = std::max(now, due);
        }
    }
    // The writes so far as letters: a capital for the look, a small one for dark. L, M, R and D.
    std::string seen(Look look) const {
        std::string out;
        for (const auto &[led, record] : keypad.writes) {
            const char name = led == kLeft ? 'L' : led == kMiddle ? 'M' : led == kRight ? 'R' : 'D';
            if (record == paint(own[led], look)) out += name;
            else if (record == paint(own[led], kUnlit)) out += static_cast<char>(name - 'A' + 'a');
            else if (record == own[led]) out += '.';
            else out += '?';
        }
        return out;
    }
};

bool about(double a, double b) { return std::fabs(a - b) < 1e-9; }

Record sample() {
    Record r{};
    for (size_t i = 0; i < r.size(); i++) r[i] = static_cast<uint8_t>(i + 1);
    return r;
}

}  // namespace

TEST(a_sweeping_record_is_a_pulse_with_the_sweeps_timing) {
    const Record o = sample();
    const Record one = paint(o, kSweeping), back = paint(o, kBack);
    CHECK(one[0x10] == 0x02 && one[0x11] == 0 && one[0x12] == 5 && one[0x13] == 100);
    CHECK(one[0x14] == 255 && one[0x15] == 0 && one[0x16] == 0);
    CHECK(back[0x10] == 0x02 && back[0x12] == 5 && back[0x13] == 255);
    for (size_t i = 0; i < o.size(); i++)
        if (i < 0x10 || i > 0x16) CHECK(one[i] == o[i] && back[i] == o[i]);
    // Whatever mode a sweeping look is given, it pulses.
    CHECK(paint(o, {kStaticMode, 255, 0, 0, kSweep}) == one);
    CHECK(shows(one, kSweeping) && shows(one, plain(kSweeping)));
    CHECK(!shows(paint(o, plain(kSweeping)), kSweeping) && !shows(one, {kPulseMode, 255, 0, 0, kSweepBack}));
    CHECK(plain(kBack) == Look{kPulseMode, 0, 255, 0});
}

TEST(only_the_two_sweep_timings_can_be_written_and_only_on_a_pulse) {
    const Record o = sample();
    writeLedPacket(0, paint(o, kSweeping), o);
    writeLedPacket(3, paint(o, kBack), o);
    writeLedPacket(1, paint(o, kUnlit), o);
    for (int bright = 0; bright < 256; bright++)
        for (int dark : {0, 99, 100, 101, 254, 255}) {
            Record r = paint(o, kSweeping);
            r[0x12] = static_cast<uint8_t>(bright);
            r[0x13] = static_cast<uint8_t>(dark);
            const bool allowed = (bright == 5 && (dark == 100 || dark == 255)) || (bright == o[0x12] && dark == o[0x13]);
            if (allowed) writeLedPacket(0, r, o);
            else CHECK_THROWS(writeLedPacket(0, r, o), std::invalid_argument);
        }
    Record steady = paint(o, kSweeping);
    steady[0x10] = 0x00;
    CHECK_THROWS(writeLedPacket(0, steady, o), std::invalid_argument);
    Record event = paint(o, kSweeping);
    event[0x11] = 1;
    CHECK_THROWS(writeLedPacket(0, event, o), std::invalid_argument);
    Record flag = paint(o, kSweeping);
    flag[0x17] ^= 1;
    CHECK_THROWS(writeLedPacket(0, flag, o), std::invalid_argument);
}

TEST(each_style_goes_to_the_settings_file_and_back) {
    TempDir dir;
    Config config;
    config.looks = {{kStaticMode, 1, 2, 3}, {kPulseMode, 4, 5, 6}, {kPulseMode, 7, 8, 9, kSweep}, {kPulseMode, 10, 11, 12, kSweepBack}};
    saveConfig(dir.path, config);
    const Looks read = loadConfig(dir.path).looks;
    CHECK(read.running == config.looks.running && read.attention == config.looks.attention);
    CHECK(read.done == config.looks.done && read.failed == config.looks.failed);
    const std::string text = get(dir.path / L"config.json");
    CHECK(text.find("\"Pulse\": false,\n      \"Style\": \"Solid\"") != std::string::npos);
    CHECK(text.find("\"Pulse\": true,\n      \"Style\": \"Pulse\"") != std::string::npos);
    // 0.4 reads a sweep as a pulse.
    CHECK(text.find("\"Pulse\": true,\n      \"Style\": \"Sweep\"") != std::string::npos);
    CHECK(text.find("\"Pulse\": true,\n      \"Style\": \"SweepBack\"") != std::string::npos);
}

TEST(a_settings_file_of_0_4_reads_as_before_and_an_unknown_style_is_passed_over) {
    TempDir dir;
    put(dir.path / L"config.json",
        "{\"ClearMinutes\": 2, \"Looks\": {\"Running\": {\"Colour\": \"0000FF\", \"Pulse\": true},"
        "\"Attention\": {\"Colour\": \"FF8000\", \"Pulse\": false, \"Style\": \"Sweep\"},"
        "\"Done\": {\"Colour\": \"00FF00\", \"Pulse\": true, \"Style\": \"Whirl\"},"
        "\"Failed\": {\"Colour\": \"FF0000\", \"Style\": 3}}}");
    const Looks looks = loadConfig(dir.path).looks;
    CHECK(looks.running == Look{kPulseMode, 0, 0, 255});
    CHECK(looks.attention == Look{kPulseMode, 255, 128, 0, kSweep});
    CHECK(looks.done == Look{kPulseMode, 0, 255, 0});
    CHECK(looks.failed == Look{kStaticMode, 255, 0, 0});
}

TEST(a_sweep_darkens_the_lights_then_starts_them_left_to_right_and_then_writes_no_more) {
    Rig r(kSweeping);
    r.run(1);
    const std::vector<double> wrote = r.until(1, 9.9);
    CHECK(r.seen(kSweeping) == "lmrdLMRD");
    REQUIRE(wrote.size() == 5);
    CHECK(about(wrote[0], 1) && about(wrote[1], 1) && about(wrote[2], 1.44) && about(wrote[3], 1.88) && about(wrote[4], 2.32));
    CHECK(std::isinf(r.c.due()));
    CHECK(!r.c.problem());
    CHECK(r.c.shown() == Status::Running);
    // The rechecks find every light in place.
    for (double now = 10; now < 60; now += 0.5) r.c.tick(now);
    CHECK(r.keypad.writes.size() == 8);
}

TEST(a_tick_before_a_light_is_due_writes_nothing) {
    Rig r(kSweeping);
    r.run(1);
    r.c.tick(1);
    r.c.tick(1);
    CHECK(r.seen(kSweeping) == "lmrdL");
    CHECK(about(r.c.due(), 1.44));
    r.c.tick(1.43);
    CHECK(r.keypad.writes.size() == 5);
    r.c.tick(1.5);  // late: the next keeps its distance from this one
    CHECK(r.seen(kSweeping) == "lmrdLM");
    CHECK(about(r.c.due(), 1.94));
}

TEST(a_sweep_starts_again_after_the_keypad_was_replugged) {
    Rig r(kSweeping);
    r.run(1);
    r.until(1, 5);
    r.keypad.records = r.own;  // as a replugged keypad has them
    r.keypad.writes.clear();
    r.until(5, 10.9);
    CHECK(r.keypad.writes.empty());
    r.until(11, 20);
    CHECK(r.seen(kSweeping) == "lmrdLMRD");
}

TEST(there_and_back_pulses_each_light_in_turn_and_puts_it_out_two_turns_later) {
    Rig r(kBack);
    r.run(1);
    const std::vector<double> wrote = r.until(1, 1 + 0.7 * 13 + 0.01);
    //                          dark  L M R   D   R   M   L   M   R   D   R   M   L   M
    CHECK(r.seen(kBack) == "lmrd" "L" "M" "Rl" "Dm" "R" "Md" "Lr" "M" "Rl" "Dm" "R" "Md" "Lr" "M");
    REQUIRE(wrote.size() == 15);
    for (size_t i = 1; i < wrote.size(); i++) CHECK(about(wrote[i], 1 + 0.7 * static_cast<double>(i - 1)));
    CHECK(!r.c.problem());
}

TEST(there_and_back_goes_on_in_the_same_pattern_for_minutes) {
    Rig r(kBack);
    r.run(1);
    r.until(1, 1 + 0.7 * 14 - 0.01);  // dark, then 14 turns: the pattern from here repeats every six
    r.keypad.writes.clear();
    // Not for longer: a session that says nothing for half an hour is taken to have ended.
    r.until(1 + 0.7 * 14, 1 + 0.7 * (14 + 6 * 120) - 0.01);
    std::string round;
    for (int i = 0; i < 120; i++) round += "RlDmRMdLrM";
    CHECK(r.seen(kBack) == round);
}

TEST(a_light_that_someone_else_set_is_left_alone_through_a_sweep) {
    for (Look look : {kSweeping, kBack}) {
        Rig r(look);
        r.run(1);
        r.c.tick(1);
        Record foreign = r.own[kMiddle];
        foreign[0x10] = 0x08;
        r.keypad.records[kMiddle] = foreign;
        r.until(1, 30);
        CHECK(r.keypad.records[kMiddle] == foreign);
        for (size_t i = 4; i < r.keypad.writes.size(); i++) CHECK(r.keypad.writes[i].first != kMiddle);
        CHECK(!r.c.problem());
        r.stop(31);
        r.c.tick(31);
        CHECK(r.keypad.records[kMiddle] == foreign);
        CHECK(r.keypad.records[kLeft] == r.own[kLeft] && r.keypad.records[kDial] == r.own[kDial]);
    }
}

TEST(idle_restores_the_users_lighting_from_the_middle_of_a_sweep) {
    for (Look look : {kSweeping, kBack}) {
        Rig r(look);
        r.run(1);
        r.until(1, 2);
        r.stop(2.1);
        r.c.tick(2.1);
        CHECK(r.keypad.records == r.own);
        CHECK(std::isinf(r.c.due()));
        const size_t writes = r.keypad.writes.size();
        for (double now = 2.2; now < 40; now += 0.3) r.c.tick(now);
        CHECK(r.keypad.writes.size() == writes);
        CHECK(!r.lights.painted());
    }
}

TEST(restore_ends_a_sweep_and_pause_keeps_it_ended) {
    Rig r(kBack);
    r.run(1);
    r.until(1, 3);
    r.c.setPaused(true);
    CHECK(r.c.restore());
    CHECK(r.keypad.records == r.own);
    const size_t writes = r.keypad.writes.size();
    for (double now = 3; now < 30; now += 0.35) r.c.tick(now);
    CHECK(r.keypad.writes.size() == writes);
    r.c.setPaused(false);
    r.keypad.writes.clear();
    r.until(30, 30.71);
    CHECK(r.seen(kBack) == "lmrdLM");
}

TEST(no_light_of_a_sweep_is_written_while_suspended_or_quiet) {
    Rig r(kBack);
    r.run(1);
    r.until(1, 2);
    r.c.suspend();
    size_t writes = r.keypad.writes.size();
    for (double now = 2; now < 20; now += 0.35) r.c.tick(now);
    CHECK(r.keypad.writes.size() == writes);
    r.c.resume();
    r.c.tick(20);
    CHECK(r.keypad.writes.size() > writes);
    r.c.quietUntil(40);
    writes = r.keypad.writes.size();
    for (double now = 20; now < 40; now += 0.35) r.c.tick(now);
    CHECK(r.keypad.writes.size() == writes);
}

TEST(a_stale_connection_in_the_middle_of_a_sweep_is_replaced_and_the_sweep_goes_on) {
    Rig r(kBack);
    r.run(1);
    r.until(1, 1.71);
    r.keypad.failOnce = true;
    r.until(2.4, 3.11);
    CHECK(!r.c.problem());
    CHECK(r.seen(kBack) == "lmrdLMRlDm");
}

TEST(a_keypad_unplugged_in_a_sweep_is_a_problem_and_the_sweep_starts_again_when_it_is_back) {
    Rig r(kSweeping);
    r.run(1);
    r.c.tick(1);
    r.c.tick(1);
    r.keypad.pulled = true;
    r.c.tick(1.44);
    CHECK(r.c.problem().has_value());
    CHECK(std::isinf(r.c.due()));
    r.keypad.pulled = false;
    r.keypad.records = r.own;
    r.keypad.writes.clear();
    r.c.tick(5);
    CHECK(r.keypad.writes.empty());  // not before the recheck
    r.until(11.5, 20);
    CHECK(r.seen(kSweeping) == "lmrdLMRD");
    CHECK(!r.c.problem());
}

TEST(everything_a_sweep_may_write_is_on_disk_before_its_first_write_and_the_file_then_rests) {
    Rig r(kBack);
    r.run(1);
    LightingStore store(r.dir.path);
    KeypadLights lights(store);
    Line line(r.keypad);
    lights.prepare(line, {kBack, kUnlit});
    CHECK(r.keypad.writes.empty() && r.keypad.records == r.own);
    const auto saved = store.load();
    REQUIRE(saved.has_value());
    CHECK(saved->painted && saved->originals == r.own);
    for (int led = 0; led < kLeds; led++) {
        REQUIRE(saved->written[led].size() == 2);
        CHECK(saved->written[led][0] == paint(r.own[led], kBack) && saved->written[led][1] == paint(r.own[led], kUnlit));
    }
    const std::string file = get(store.location()), looks = get(store.looksPath());
    CHECK(looks.find("0200ff00") != std::string::npos || looks.find("0200FF00") != std::string::npos);
    CHECK(looks.find("00000000") != std::string::npos);

    CHECK(lights.step(line, kLeft, kBack));
    CHECK(r.keypad.records[kLeft] == paint(r.own[kLeft], kBack));
    // With both files gone a step still knows what it may write, and makes neither anew.
    DeleteFileW(store.location().c_str());
    DeleteFileW(store.looksPath().c_str());
    CHECK(lights.step(line, kLeft, kUnlit));
    CHECK(!fs::exists(store.location()) && !fs::exists(store.looksPath()));
    put(store.location(), file);
    put(store.looksPath(), looks);

    // A crash here: the next start restores from the file.
    LightingStore later(r.dir.path);
    KeypadLights restored(later);
    r.keypad.records[kRight] = paint(r.own[kRight], kBack);
    restored.apply(line, std::nullopt);
    CHECK(r.keypad.records == r.own);
}

TEST(a_step_needs_the_lights_made_ready_and_a_look_that_was) {
    Rig r(kSweeping);
    Line line(r.keypad);
    CHECK_THROWS(r.lights.step(line, 0, kSweeping), std::logic_error);
    r.lights.prepare(line, {kSweeping});
    CHECK(r.lights.prepared());
    CHECK_THROWS(r.lights.step(line, 0, kBack), std::logic_error);
    CHECK(!r.lights.prepared());
    CHECK(r.keypad.writes.empty());
    r.lights.prepare(line, {kSweeping});
    r.keypad.pulled = true;
    CHECK_THROWS(r.lights.step(line, 0, kSweeping), PortError);
    CHECK(!r.lights.prepared());
    r.keypad.pulled = false;
    r.lights.prepare(line, {kSweeping});
    r.lights.apply(line, std::nullopt);  // anything else done to the lights ends the readiness
    CHECK(!r.lights.prepared());
}

TEST(a_preview_of_a_sweep_shows_for_eight_seconds) {
    Rig r(kSweeping);
    CHECK(r.c.previewTime(Status::Running) == 8 && r.c.previewTime(Status::Done) == 3);
    r.c.preview(Status::Running, 1);
    r.until(1, 8.9);
    CHECK(r.seen(kSweeping) == "lmrdLMRD");
    r.c.tick(9);
    CHECK(r.keypad.records == r.own);
}

TEST(a_change_from_a_sweep_to_a_steady_look_paints_every_light_at_once) {
    Rig r(kBack);
    r.run(1);
    r.until(1, 4);
    Event e;
    e.tool = "claude";
    e.name = "Stop";
    e.session = "s";
    e.turn = "t";
    r.board.handle(e, 4.1);
    r.c.tick(4.1);
    for (const Record &record : r.keypad.records) CHECK(shows(record, Looks{}.done));
    CHECK(std::isinf(r.c.due()));
}

TEST(a_damaged_lighting_file_with_a_sweeping_or_dark_light_showing_writes_nothing) {
    for (Look left : {kBack, kUnlit}) {
        Rig r(kBack);
        r.keypad.records[kLeft] = paint(r.own[kLeft], left);
        put(r.store.location(), "not json");
        r.run(1);
        r.until(1, 5);
        CHECK(r.keypad.writes.empty());
        CHECK(r.c.problem().has_value());
    }
}
