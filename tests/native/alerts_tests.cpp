// Which waits to tell the user of, and when.
#include "check.h"
#include "core/alerts.h"

using namespace tl;

namespace {

SessionInfo waiting(double asked, const char *id = "a") {
    return {.tool = "claude", .session = id, .status = Status::Attention, .seen = asked, .since = asked,
            .asked = asked, .requests = {{asked, 1}}};
}

struct Rig {
    Alerts alerts;
    AlertWhen when = AlertWhen::Away;
    bool atHand = false;
    // How many are told of.
    size_t look(const std::vector<SessionInfo> &sessions, double now) {
        return alerts.look(sessions, now, when, [this](const SessionInfo &) { return atHand; }).size();
    }
};

}  // namespace

TEST(told_once_five_seconds_into_a_wait) {
    Rig r;
    const std::vector all{waiting(10)};
    CHECK(r.look(all, 10) == 0);
    CHECK(r.look(all, 14.9) == 0);
    CHECK(r.look(all, 15) == 1);
    CHECK(r.look(all, 16) == 0);
    CHECK(r.look(all, 900) == 0);
}

TEST(an_answer_within_five_seconds_tells_nothing) {
    Rig r;
    auto one = waiting(10);
    CHECK(r.look({one}, 12) == 0);
    one.status = Status::Running;
    CHECK(r.look({one}, 15) == 0);
    CHECK(r.look({}, 20) == 0);
}

TEST(a_new_wait_is_told_again) {
    Rig r;
    auto running = waiting(0);
    running.status = Status::Running;
    CHECK(r.look({waiting(10)}, 15) == 1);
    CHECK(r.look({running}, 20) == 0);
    CHECK(r.look({waiting(30)}, 31) == 0);
    CHECK(r.look({waiting(30)}, 35) == 1);
}

TEST(a_second_request_in_the_same_wait_is_told_too) {
    Rig r;
    CHECK(r.look({waiting(10)}, 15) == 1);
    CHECK(r.look({waiting(20)}, 24) == 0);
    CHECK(r.look({waiting(20)}, 25) == 1);
    CHECK(r.look({waiting(10)}, 40) == 0);  // that one was answered, and the first still waits
    Rig seen;
    seen.atHand = true;  // for the first only
    CHECK(seen.look({waiting(10)}, 15) == 0);
    seen.atHand = false;
    CHECK(seen.look({waiting(20)}, 25) == 1);
}

TEST(overlapping_requests_in_one_chat_each_get_their_own_five_seconds) {
    StatusBoard board;
    Rig r;
    r.when = AlertWhen::Always;
    const auto ask = [&](const char *tool, double now) {
        Event e;
        e.tool = "claude";
        e.session = "chat";
        e.name = "PermissionRequest";
        e.toolName = tool;
        board.handle(e, now);
    };
    ask("Bash", 2);
    CHECK(r.look(board.sessions(2), 2) == 0);
    ask("Edit", 5);
    CHECK(r.look(board.sessions(5), 5) == 0);
    CHECK(r.look(board.sessions(7), 7) == 1);
    CHECK(r.look(board.sessions(9), 9) == 0);
    CHECK(r.look(board.sessions(10), 10) == 1);
    CHECK(r.look(board.sessions(12), 12) == 0);

    // The engine clock can give two different requests the very same time.
    ask("Read", 15);
    ask("Write", 15);
    CHECK(r.look(board.sessions(20), 20) == 2);
    CHECK(r.look(board.sessions(21), 21) == 0);
}

TEST(each_chat_is_told_of_by_itself) {
    Rig r;
    CHECK(r.look({waiting(10), waiting(12, "b")}, 15) == 1);
    CHECK(r.look({waiting(10), waiting(12, "b")}, 17) == 1);
    CHECK(r.look({waiting(20, "c"), waiting(20, "d")}, 25) == 2);
}

TEST(away_is_not_told_if_its_app_was_in_front_meanwhile) {
    Rig r;
    r.atHand = true;
    CHECK(r.look({waiting(10)}, 11) == 0);
    r.atHand = false;
    CHECK(r.look({waiting(10)}, 15) == 0);
    CHECK(r.look({waiting(10)}, 60) == 0);
}

TEST(always_is_told_all_the_same) {
    Rig r;
    r.when = AlertWhen::Always;
    r.atHand = true;
    CHECK(r.look({waiting(10)}, 11) == 0);
    CHECK(r.look({waiting(10)}, 15) == 1);
}

TEST(off_tells_nothing_and_once_it_is_on_the_wait_is_told) {
    Rig r;
    r.when = AlertWhen::Off;
    CHECK(r.look({waiting(10)}, 15) == 0);
    r.when = AlertWhen::Away;
    CHECK(r.look({waiting(10)}, 20) == 1);
    CHECK(r.look({waiting(10)}, 21) == 0);
}

TEST(what_is_in_front_is_only_asked_for_a_wait_and_only_for_away) {
    Alerts alerts;
    int asked = 0;
    const auto count = [&](const SessionInfo &) { return ++asked < 0; };
    auto running = waiting(10);
    running.status = Status::Running;
    alerts.look({running}, 15, AlertWhen::Away, count);
    alerts.look({waiting(20)}, 21, AlertWhen::Always, count);
    alerts.look({waiting(20)}, 21, AlertWhen::Off, count);
    CHECK(asked == 0);
    alerts.look({waiting(20)}, 22, AlertWhen::Away, count);
    CHECK(asked == 1);
}

TEST(a_newer_request_that_is_answered_at_once_does_not_bring_back_the_older) {
    for (const bool seen : {false, true}) {  // told of, or seen in its app
        Rig r;
        r.atHand = seen;
        CHECK(r.look({waiting(10)}, 15) == (seen ? 0u : 1u));
        r.atHand = false;
        CHECK(r.look({waiting(20)}, 20) == 0);
        CHECK(r.look({waiting(10)}, 22) == 0);
    }
    Rig r;  // and one that was neither is told of
    CHECK(r.look({waiting(10)}, 11) == 0);
    CHECK(r.look({waiting(12)}, 12) == 0);
    CHECK(r.look({waiting(10)}, 15) == 1);
}

TEST(what_was_in_front_counts_also_while_nothing_is_to_be_told) {
    Rig r;
    const auto quietly = [&](double asked, double now) {
        return r.alerts.look({waiting(asked)}, now, r.when, [&](const SessionInfo &) { return r.atHand; }, true).size();
    };
    r.atHand = true;
    CHECK(quietly(10, 11) == 0);
    r.atHand = false;
    CHECK(r.look({waiting(10)}, 20) == 0);
    CHECK(quietly(30, 40) == 0);
    CHECK(r.look({waiting(30)}, 41) == 1);  // nobody saw that one
}

TEST(A_snooze_rearms_only_its_own_alert_while_another_wait_in_the_chat_stays_visible) {
    StatusBoard board;
    Rig r;
    Event e;
    e.tool = "claude";
    e.name = "PermissionRequest";
    e.session = "chat";
    board.handle(e, 1);
    board.handle(e, 2);
    const auto id = board.sessions(3).front().requests.front().serial;
    CHECK(r.look(board.sessions(7), 7) == 2);
    board.remind(id, Reminder::FiveMinutes, 10);
    CHECK(r.look(board.sessions(15), 15) == 0);
    CHECK(r.look(board.sessions(310), 310) == 0);
    CHECK(r.look(board.sessions(314.9), 314.9) == 0);
    CHECK(r.alerts.look(board.sessions(315), 315, r.when, [](const auto &) { return false; }, true).empty());
    CHECK(r.alerts.look(board.sessions(316), 316, r.when, [](const auto &) { return false; }) ==
          std::vector<std::uint64_t>{id});
    CHECK(r.look(board.sessions(320), 320) == 0);
    board.remind(id, Reminder::Seen, 321);
    board.remind(id, Reminder::Restore, 322);
    r.atHand = true;
    CHECK(r.look(board.sessions(322), 322) == 0);
    r.atHand = false;
    CHECK(r.look(board.sessions(330), 330) == 0);
}
