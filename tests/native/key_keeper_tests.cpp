// Lending keys over a connection that may be stale or absent.
#include <memory>

#include "check.h"
#include "core/key_keeper.h"
#include "temp.h"

using namespace tl;

namespace {

struct Shared : LedPort {
    std::shared_ptr<SimulatedPort> pad;
    explicit Shared(std::shared_ptr<SimulatedPort> p) : pad(std::move(p)) {}
    Record read(int led) override { return pad->read(led); }
    void write(int led, const Record &record, const Record &original) override { pad->write(led, record, original); }
    Record readKey(int key) override { return pad->readKey(key); }
    void writeKey(int key, const Record &record, const Record &original) override {
        pad->writeKey(key, record, original);
    }
};

struct Setup {
    TempDir dir;
    std::shared_ptr<SimulatedPort> pad = std::make_shared<SimulatedPort>();
    int connects = 0;
    bool absent = false;
    KeyKeeper keeper{dir.path, [this]() -> std::unique_ptr<LedPort> {
                         ++connects;
                         if (absent) throw PortError("No FiiO KB1 found.");
                         return std::make_unique<Shared>(pad);
                     }};
    KeyWishes one{};
    Setup() { one[2].take = true; }
};

}  // namespace

TEST(KeyKeeper_opens_nothing_without_need) {
    Setup s;
    CHECK(s.keeper.keep({}));
    CHECK(s.connects == 0);
    CHECK(s.keeper.taken() == 0);
}

TEST(KeyKeeper_keeps_its_connection_and_replaces_a_stale_one) {
    Setup s;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.keeper.keep(s.one));
    CHECK(s.connects == 1);
    s.pad->failOnce = true;
    CHECK(s.keeper.keep(s.one));
    CHECK(s.connects == 2);
    CHECK(s.keeper.taken() == 1u << 2);
    CHECK(!s.keeper.problem());
}

TEST(KeyKeeper_says_why_it_failed_and_recovers) {
    Setup s;
    const auto own = s.pad->keys;
    CHECK(s.keeper.keep(s.one));
    s.absent = true;
    s.pad->failOnce = true;
    CHECK(!s.keeper.keep({}));
    CHECK(s.keeper.taken() == 0);
    CHECK(s.keeper.problem() == "No FiiO KB1 found.");
    s.absent = false;
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.problem());
    CHECK(s.pad->keys == own);
    const int before = s.connects;
    CHECK(s.keeper.keep({}));  // nothing is owed now
    CHECK(s.connects == before);
}

TEST(KeyKeeper_reports_a_damaged_file) {
    Setup s;
    s.pad->keys[2] = neutral(2, s.pad->keys[2]);
    put(s.dir.path / L"keys.json", "{");
    CHECK(!s.keeper.keep({}));
    CHECK(s.keeper.problem().value_or("").find("damaged") != std::string::npos);
}

TEST(KeyKeeper_forgets_what_it_said_once_nothing_is_wished) {
    Setup s;
    KeyWishes media{};
    media[2] = {true, uint8_t{14}};  // which the left key sends by itself
    media[0].take = true;
    CHECK(s.keeper.keep(media));
    s.pad->keys[2][20] = 0x55;
    media[0].take = false;
    CHECK(s.keeper.keep(media));
    CHECK(s.keeper.problem());
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.problem());
}

TEST(KeyKeeper_says_which_key_another_program_has_changed) {
    Setup s;
    KeyWishes two = s.one;
    two[0].take = true;
    CHECK(s.keeper.keep(two));
    s.pad->keys[2][20] = 0x55;
    s.pad->keys[2][16] = 0x03;
    CHECK(s.keeper.keep(two));
    CHECK(s.keeper.taken() == 1u);
    CHECK(s.keeper.problem().value_or("").find("left key") != std::string::npos);
    CHECK(s.keeper.keep({}));
    CHECK(!s.keeper.problem());
}
