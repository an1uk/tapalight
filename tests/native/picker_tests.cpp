// The open list of chats: its order, what turning does, and when it goes.
#include <string>
#include <vector>

#include "actions/picker.h"
#include "check.h"

using namespace tl;

namespace {

SessionInfo chat(const char *id, Status status, double since, const char *tool = "claude") {
    return {.tool = tool, .session = id, .status = status, .seen = since, .since = since,
            .asked = status == Status::Attention ? since : 0};
}
SessionInfo waits(const char *id, double since) { return chat(id, Status::Attention, since); }

std::string ids(const Picker &picker) {
    std::string all;
    for (const SessionInfo &row : picker.view(0).rows) all += (all.empty() ? "" : " ") + row.session;
    return all;
}
std::string chosen(const Picker &picker) {
    const PickerView view = picker.view(0);
    return view.chosen < view.rows.size() ? view.rows[view.chosen].session : "";
}

}  // namespace

TEST(The_newest_wait_comes_first_and_is_chosen) {
    Picker picker;
    CHECK(!picker.isOpen());
    CHECK(picker.open({waits("b", 20), chat("d", Status::Done, 99), waits("a", 30), waits("c", 10)}, 100));
    CHECK(picker.isOpen());
    CHECK(ids(picker) == "a b c d");
    CHECK(chosen(picker) == "a");
    // One that has asked again is the newest, however long its wait is.
    SessionInfo again = waits("c", 10);
    again.asked = 40;
    CHECK(picker.open({waits("a", 30), again}, 100));
    CHECK(ids(picker) == "c a");
}

TEST(Finished_comes_before_failed_and_failed_before_working) {
    Picker picker;
    picker.open({chat("w1", Status::Running, 1), chat("w2", Status::Running, 2), chat("f1", Status::Failed, 3),
                 chat("f2", Status::Failed, 4), chat("d1", Status::Done, 5), chat("d2", Status::Done, 6)}, 100);
    CHECK(ids(picker) == "d2 d1 f2 f1 w2 w1");
}

TEST(The_choice_stops_at_both_ends) {
    Picker picker;
    picker.open({waits("a", 3), waits("b", 2), waits("c", 1)}, 100);
    picker.turn(false, 100);
    CHECK(chosen(picker) == "a");
    for (const char *next : {"b", "c", "c"}) {
        picker.turn(true, 100);
        CHECK(chosen(picker) == next);
    }
    picker.turn(false, 100);
    CHECK(chosen(picker) == "b");
}

TEST(Rows_keep_their_places_while_the_list_is_open) {
    Picker picker;
    picker.open({waits("a", 3), waits("b", 2), chat("c", Status::Running, 1)}, 100);
    picker.turn(true, 100);
    picker.refresh({waits("new", 101), chat("b", Status::Done, 101), waits("c", 101), waits("a", 3)});
    CHECK(ids(picker) == "a b c new");
    CHECK(chosen(picker) == "b");
    CHECK(picker.view(0).rows[1].status == Status::Done);
    CHECK(picker.view(0).rows[1].since == 101);
    CHECK(picker.view(0).rows[2].status == Status::Attention);
}

TEST(The_list_closes_if_the_chosen_chat_has_gone_and_else_the_choice_stays_on_it) {
    Picker picker;
    const std::vector<SessionInfo> all{waits("a", 3), waits("b", 2), waits("c", 1)};
    picker.open(all, 100);
    picker.turn(true, 100);
    picker.refresh({all[1], all[2]});  // the one above it has gone
    CHECK(ids(picker) == "b c");
    CHECK(chosen(picker) == "b");
    picker.refresh({all[2]});
    CHECK(!picker.isOpen());
    CHECK(!picker.close());
    // The same id of another tool is another chat.
    picker.open({chat("x", Status::Attention, 1, "codex")}, 100);
    picker.refresh({chat("x", Status::Attention, 1, "claude")});
    CHECK(!picker.isOpen());
}

TEST(The_list_ends_four_seconds_after_it_was_last_touched) {
    Picker picker;
    CHECK(!picker.expired(1e9));  // there is none
    picker.open({waits("a", 3), waits("b", 2)}, 100);
    CHECK(!picker.expired(103.9));
    CHECK(picker.expired(104));
    picker.turn(true, 103);
    picker.refresh({waits("a", 3), waits("b", 2)});
    CHECK(!picker.expired(106.9));
    CHECK(picker.expired(107));
}

TEST(With_no_chat_the_list_does_not_open) {
    Picker picker;
    CHECK(!picker.open({}, 1));
    CHECK(!picker.isOpen());
    picker.turn(true, 1);
    picker.refresh({waits("a", 1)});
    CHECK(!picker.isOpen());
    CHECK(!picker.close());
}

TEST(Closing_the_list_gives_the_chosen_chat_once) {
    Picker picker;
    picker.open({waits("a", 3), waits("b", 2)}, 100);
    picker.turn(true, 100);
    CHECK(picker.view(123).now == 123);
    const auto session = picker.close();
    REQUIRE(session);
    CHECK(session->session == "b");
    CHECK(!picker.isOpen());
    CHECK(!picker.close());
}
