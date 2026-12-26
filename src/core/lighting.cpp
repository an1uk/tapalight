#include "core/lighting.h"

#include <windows.h>

#include <algorithm>
#include <stdexcept>
#include <string>

#include "core/json.h"
#include "core/text.h"

namespace tl {
namespace {

namespace fs = std::filesystem;

constexpr const wchar_t *kState = L"lighting2.json", *kOldState = L"lighting.json", *kLooks = L"looks.json";

// The members both lighting files share. Nothing unless there are exactly four whole records.
std::optional<Saved> parseState(Json &root) {
    const Json *painted = root.find("Painted"), *records = root.find("Records");
    if (!painted || painted->kind != Json::Kind::Bool || !isArray(records, kLeds)) return std::nullopt;
    Saved saved{painted->boolean, {}, {}};
    for (int led = 0; led < kLeds; led++)
        if (!fromHex(records->items[led], saved.originals[led].data(), saved.originals[led].size())) return std::nullopt;
    return saved;
}

std::optional<Saved> parseNew(const std::string &text) {
    auto root = parseJson(text);
    if (!root) return std::nullopt;
    auto saved = parseState(*root);
    const Json *written = root->find("Written");
    if (!saved || !isArray(written, kLeds)) return std::nullopt;
    for (int led = 0; led < kLeds; led++) {
        const Json &set = written->items[led];
        if (set.kind != Json::Kind::Array) return std::nullopt;
        for (const Json &item : set.items) {
            Record record{};
            if (!fromHex(item, record.data(), record.size())) return std::nullopt;
            saved->written[led].push_back(record);
        }
    }
    return saved;
}

// 0.1.0 kept no list of what it wrote: while painted, any of the four default looks was its own.
std::optional<Saved> parseOld(const std::string &text) {
    auto root = parseJson(text);
    if (!root) return std::nullopt;
    auto saved = parseState(*root);
    if (saved && saved->painted) {
        const Looks defaults;
        for (int led = 0; led < kLeds; led++)
            for (Look look : {defaults.running, defaults.attention, defaults.done, defaults.failed})
                saved->written[led].push_back(paint(saved->originals[led], look));
    }
    return saved;
}

std::vector<Look> defaultLooks() {
    const Looks looks;
    return {looks.running, looks.attention, looks.done, looks.failed};
}

void add(std::vector<Look> &looks, Look look) {
    if (std::find(looks.begin(), looks.end(), look) == looks.end()) looks.push_back(look);
}

// Nothing if the text is not a list of looks.
std::optional<std::vector<Look>> parseLooks(const std::string &text) {
    const auto root = parseJson(text);
    if (!root || root->kind != Json::Kind::Array) return std::nullopt;
    std::vector<Look> looks = defaultLooks();
    for (const Json &item : root->items) {
        uint8_t b[4] = {};
        if (!fromHex(item, b, 4)) return std::nullopt;
        add(looks, {b[0], b[1], b[2], b[3]});
    }
    return looks;
}

// Best effort: what is left is noticed by requireOldFileGone().
void removeFile(const fs::path &file) {
    if (DeleteFileW(file.c_str())) return;
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);  // it may be read-only
    DeleteFileW(file.c_str());
}

// The look of a record that paint() made.
Look lookOf(const Record &record) { return {record[0x10], record[0x14], record[0x15], record[0x16]}; }

}  // namespace

LightingStore::LightingStore(fs::path folder) : folder_(std::move(folder)) {}

fs::path LightingStore::location() const { return folder_ / kState; }

fs::path LightingStore::looksPath() const { return folder_ / kLooks; }

std::optional<Saved> LightingStore::load() {
    std::optional<Saved> saved;
    if (const auto text = readFile(location())) {
        saved = parseNew(*text);
        if (!saved) throw Damaged(utf8(location().native()));
    }

    const fs::path old = folder_ / kOldState;
    const auto text = readFile(old);
    if (!text) return saved;
    const auto older = parseOld(*text);
    if (!older) {  // kept
        if (!saved) throw Damaged(utf8(old.native()));
        return saved;
    }
    // Take it over if it is all there is, or if 0.1.0 has painted since our last restore. Otherwise it
    // is left from a takeover cut short, and 0.1.0 must not find it beside our colours.
    if (!saved || (!saved->painted && older->painted)) {
        std::vector<Look> looks;
        for (const auto &set : older->written)
            for (const Record &record : set) looks.push_back(lookOf(record));
        if (!looks.empty()) remember(looks);
        save(*older);
        saved = older;
    }
    removeFile(old);
    return saved;
}

void LightingStore::requireOldFileGone() {
    const fs::path old = folder_ / kOldState;
    const auto text = readFile(old);
    if (text && parseOld(*text)) cannot("remove", old);
}

LooksFile LightingStore::looksFile() {
    const auto text = readFile(folder_ / kLooks);
    if (!text) return LooksFile::Missing;
    return parseLooks(*text) ? LooksFile::Good : LooksFile::Damaged;
}

void LightingStore::save(const Saved &saved) {
    Json painted;
    painted.kind = Json::Kind::Bool;
    painted.boolean = saved.painted;
    Json records = jsonArray(), written = jsonArray();
    for (int led = 0; led < kLeds; led++) {
        records.items.push_back(jsonString(toHex(saved.originals[led].data(), saved.originals[led].size())));
        Json set = jsonArray();
        for (const Record &record : saved.written[led])
            set.items.push_back(jsonString(toHex(record.data(), record.size())));
        written.items.push_back(std::move(set));
    }
    Json root;
    root.kind = Json::Kind::Object;
    root.members = {{"Painted", painted}, {"Records", records}, {"Written", written}};
    writeFile(location(), writeJson(root, "\n"));
}

std::vector<Look> LightingStore::everWritten() {
    const auto text = readFile(folder_ / kLooks);
    if (!text) return defaultLooks();
    return parseLooks(*text).value_or(defaultLooks());
}

void LightingStore::remember(Look look) { remember(std::vector<Look>{look}); }

void LightingStore::remember(const std::vector<Look> &more) {
    const fs::path file = folder_ / kLooks;
    const auto text = readFile(file);
    auto looks = text ? parseLooks(*text) : std::nullopt;
    const bool readable = looks.has_value();
    if (text && !readable) keepCopy(file, *text);
    if (!looks) looks = defaultLooks();
    const size_t before = looks->size();
    for (Look look : more) add(*looks, look);
    if (readable && looks->size() == before) return;
    Json root = jsonArray();
    for (const Look &each : *looks) {
        const uint8_t b[4] = {each.mode, each.r, each.g, each.b};
        root.items.push_back(jsonString(toHex(b, 4)));
    }
    writeFile(file, writeJson(root, "\n"));
}

KeypadLights::KeypadLights(LightingStore &store) : store_(store) {}

void KeypadLights::setConfiguredLooks(std::vector<Look> looks) { configured_ = std::move(looks); }

bool KeypadLights::painted() {
    try {
        const auto saved = store_.load();
        if (saved) return saved->painted;
        return store_.looksFile() != LooksFile::Missing;  // lit once, and what was there is lost
    } catch (const Damaged &) {
        return true;
    } catch (const FileError &) {
        return true;
    }
}

namespace {

Record readTwice(LedPort &port, int led) {
    const Record record = port.read(led);
    if (port.read(led) != record) throw PortError("LED " + std::to_string(led) + " could not be read reliably");
    return record;
}

bool holdsRecord(const std::vector<Record> &written, const Record &record) {
    return std::find(written.begin(), written.end(), record) != written.end();
}

}  // namespace

std::optional<KeypadLights::Found> KeypadLights::find(LedPort &port, bool painting) {
    prepared_.reset();
    std::array<Record, kLeds> current;
    for (int led = 0; led < kLeds; led++) current[led] = readTwice(port, led);

    std::optional<Saved> saved;
    std::optional<std::string> untrusted;  // the lighting file that is damaged, or gone after painting
    try {
        saved = store_.load();
        if (!saved && store_.looksFile() != LooksFile::Missing) untrusted = utf8(store_.location().native());
    } catch (const Damaged &damaged) {
        untrusted = damaged.what();
    }
    if (untrusted) {
        // A damaged looks.json leaves no telling which colours are ours, so no key can be trusted.
        bool refuse = store_.looksFile() == LooksFile::Damaged;
        std::vector<Look> ours = store_.everWritten();
        ours.insert(ours.end(), configured_.begin(), configured_.end());
        for (const Record &record : current)
            for (Look each : ours) refuse = refuse || shows(record, each);
        if (refuse)
            throw Damaged("Your saved lighting is damaged. Unplug the keypad, delete " + *untrusted + " and " +
                          utf8(store_.looksPath().native()) + ", then plug it in again.");
    }
    if (painting && saved) store_.requireOldFileGone();

    const bool painted = saved && saved->painted;
    if (!painting && !painted) return std::nullopt;
    // Not painted: what the keypad shows is the user's own, whatever its colour.
    return Found{current, painted ? *saved : Saved{true, current, {}}, painted};
}

// All of this is on disk before the first write.
void KeypadLights::record(const Saved &state, bool painted, bool added, std::vector<Look> looks) {
    for (const auto &set : state.written)
        for (const Record &record : set) looks.push_back(lookOf(record));
    for (Look &look : looks) look = plain(look);
    const bool first = store_.looksFile() == LooksFile::Missing;
    store_.remember(looks);
    try {
        // The file holds a painted state already unless this changes it: do not rewrite it at every recheck.
        if (!painted || added) store_.save(state);
    } catch (const FileError &) {
        // Nothing has been written, so a looks.json made just now must not suggest a lost state.
        if (first) DeleteFileW(store_.looksPath().c_str());
        throw;
    }
}

void KeypadLights::apply(LedPort &port, std::optional<Look> look, const Overrides &overrides) {
    std::vector<Look> looks;
    if (look) looks.push_back(*look);
    for (const auto &other : overrides)
        if (other) looks.push_back(*other);
    auto found = find(port, !looks.empty());
    if (!found) return;
    Saved &state = found->state;

    std::array<std::optional<Record>, kLeds> wanted;
    bool added = false;  // a record that the file does not hold yet
    for (int led = 0; led < kLeds; led++) {
        const Record &original = state.originals[led];
        auto &written = state.written[led];
        // Anything we did not put there was set by someone else: never overwrite it.
        if (found->current[led] != original && !holdsRecord(written, found->current[led])) continue;
        const auto &which = overrides[led] ? overrides[led] : look;
        const Record next = which ? paint(original, *which) : original;
        if (next == found->current[led]) continue;
        wanted[led] = next;
        if (which && !holdsRecord(written, next)) {
            written.push_back(next);
            added = true;
        }
    }

    if (!looks.empty()) record(state, found->painted, added, looks);

    for (int led = 0; led < kLeds; led++) {
        if (!wanted[led]) continue;
        port.write(led, *wanted[led], state.originals[led]);
        if (port.read(led) != *wanted[led]) throw PortError("LED " + std::to_string(led) + " did not change");
    }

    if (looks.empty()) store_.save({false, state.originals, {}});  // only once every restore is verified
}

void KeypadLights::prepare(LedPort &port, const std::vector<Look> &looks) {
    auto found = find(port, true);
    Saved &state = found->state;
    bool added = false;
    for (int led = 0; led < kLeds; led++)
        for (Look look : looks) {
            const Record next = paint(state.originals[led], look);
            if (holdsRecord(state.written[led], next)) continue;
            state.written[led].push_back(next);
            added = true;
        }
    record(state, found->painted, added, looks);
    prepared_ = std::move(state);
}

bool KeypadLights::step(LedPort &port, int led, Look look) {
    if (!prepared_) throw std::logic_error("The lights were not made ready.");
    const Record &original = prepared_->originals.at(led);
    const std::vector<Record> &written = prepared_->written[led];
    const Record next = paint(original, look);
    if (!holdsRecord(written, next)) {
        prepared_.reset();
        throw std::logic_error("That look was not made ready.");
    }
    try {
        const Record current = readTwice(port, led);
        if (current != original && !holdsRecord(written, current)) return false;
        port.write(led, next, original);
        if (port.read(led) != next) throw PortError("LED " + std::to_string(led) + " did not change");
        return true;
    } catch (...) {
        prepared_.reset();
        throw;
    }
}

bool KeypadLights::holds(LedPort &port, Look look) {
    if (!prepared_) return false;
    try {
        for (int led = 0; led < kLeds; led++) {
            const Record current = readTwice(port, led);
            const bool ours = current == prepared_->originals[led] || holdsRecord(prepared_->written[led], current);
            if (ours && current != paint(prepared_->originals[led], look)) return false;
        }
        return true;
    } catch (...) {
        prepared_.reset();
        throw;
    }
}

}  // namespace tl
