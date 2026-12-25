// Which waits to tell the user of, and when.
#include "check.h"
#include "core/alerts.h"

using namespace tl;

namespace {

SessionInfo waiting(double asked, const char *id = "a") {
    return {.tool = "claude", .session = id, .status = Status::Attention, .seen = asked, .since = asked,
            .asked = asked};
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
