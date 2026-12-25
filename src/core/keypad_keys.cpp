#include "core/keypad_keys.h"

#include <algorithm>
#include <string>
#include <utility>

#include "core/json.h"
#include "core/text.h"

namespace tl {
namespace {

namespace fs = std::filesystem;

using Lent = std::array<std::vector<KeypadKey>, kKeys>;

struct SavedKeys {
    bool assigned;  // a key of ours may still be on the keypad
    std::array<Record, kKeys> originals;
    Lent lent;  // which ones, the neutral keys left out
};

// Nothing unless it is a list for each control of whole keys.
std::optional<Lent> parseLent(const Json &list) {
    if (!isArray(&list, kKeys)) return std::nullopt;
    Lent lent;
    for (int key = 0; key < kKeys; key++) {
        if (list.items[key].kind != Json::Kind::Array) return std::nullopt;
        for (const Json &item : list.items[key].items) {
            uint8_t bytes[3];
            if (!fromHex(item, bytes, sizeof bytes)) return std::nullopt;
            lent[key].push_back({bytes[0], bytes[1], bytes[2]});
        }
    }
    return lent;
}

// Nothing unless there are a flag and exactly six whole records. Up to 0.3.1 only neutral keys were lent, and there
// was no list of them.
std::optional<SavedKeys> parseKeys(const std::string &text) {
    auto root = parseJson(text);
    if (!root) return std::nullopt;
    const Json *assigned = root->find("Assigned"), *records = root->find("Records"), *lent = root->find("Lent");
    if (!assigned || assigned->kind != Json::Kind::Bool || !isArray(records, kKeys)) return std::nullopt;
    SavedKeys saved{assigned->boolean, {}, {}};
    for (int key = 0; key < kKeys; key++)
        if (!fromHex(records->items[key], saved.originals[key].data(), saved.originals[key].size())) return std::nullopt;
    if (!lent) return saved;
    auto keys = parseLent(*lent);
    if (!keys) return std::nullopt;
    saved.lent = std::move(*keys);
    return saved;
}

void saveKeys(const fs::path &file, const SavedKeys &saved) {
    Json assigned;
    assigned.kind = Json::Kind::Bool;
    assigned.boolean = saved.assigned;
    Json records = jsonArray(), lent = jsonArray();
    for (const Record &record : saved.originals)
        records.items.push_back(jsonString(toHex(record.data(), record.size())));
    for (const auto &keys : saved.lent) {
        lent.items.push_back(jsonArray());
        for (const KeypadKey &key : keys) {
            const uint8_t bytes[] = {key.mode, key.value, key.code};
            lent.items.back().items.push_back(jsonString(toHex(bytes, sizeof bytes)));
        }
    }
    Json root;
    root.kind = Json::Kind::Object;
    root.members = {{"Assigned", assigned}, {"Records", records}, {"Lent", lent}};
    writeFile(file, writeJson(root, "\n"));
}

bool has(const std::vector<KeypadKey> &keys, const KeypadKey &key) {
    return std::ranges::find(keys, key) != keys.end();
}

bool sameFirstLayer(const Record &a, const Record &b) { return std::equal(&a[0x10], &a[0x18], &b[0x10]); }

// What the control is to hold: the user's own record if that does by itself what is wished. A neutral key that the
// user has set stays too, as Tapalight then does the rest, unless that would not be heard.
Record wantedRecord(int key, const KeyWish &wish, const Record &own) {
    const bool enough =
        wish.keys.empty() || sends(own, wish.now) || (sends(own, neutralKey(key)) && !wish.realOnly);
    return enough ? own : lending(wish.shown ? neutralKey(key) : wish.now, own);
}

}  // namespace

bool anyWish(const KeyWishes &wishes) {
    return std::ranges::any_of(wishes, [](const KeyWish &wish) { return !wish.keys.empty(); });
}

KeypadKeys::KeypadKeys(fs::path folder) : file_(std::move(folder) / L"keys.json") {}

bool KeypadKeys::owed() {
    try {
        const auto text = readFile(file_);
        if (!text) return false;
        const auto saved = parseKeys(*text);
        return !saved || saved->assigned;
    } catch (const FileError &) {
        return true;
    }
}

unsigned KeypadKeys::apply(LedPort &port, const KeyWishes &wishes, bool everything) {
    replaced_.clear();
    const auto text = readFile(file_);
    const auto saved = text ? parseKeys(*text) : std::nullopt;
    const bool damaged = text && !saved;
    // Not assigned: what the keypad holds is the user's own, a neutral key included.
    const bool assigned = saved && saved->assigned;

    std::array<Record, kKeys> current;
    for (int key = 0; key < kKeys; key++) {
        if (!everything && assigned && given_[key] == wantedRecord(key, wishes[key], saved->originals[key])) {
            current[key] = *given_[key];
            continue;
        }
        current[key] = port.readKey(key);
        if (port.readKey(key) != current[key])
            throw PortError("Key " + std::to_string(key) + " could not be read reliably");
    }
    const bool first = !std::exchange(looked_, true);

    if (damaged) {
        for (const Record &record : current)
            if (record[0x10] == kKeyboardMode)  // perhaps ours, and what it replaced is lost
                throw Damaged("Your saved key assignments are damaged. Unplug the keypad, delete " +
                              utf8(file_.native()) + ", then plug it in again.");
        keepCopy(file_, *text);
        // A media key of ours cannot be told from one of the user's own.
        setAside_ = "Your saved key assignments were damaged and have been set aside. If a control no longer does what "
                    "it did by itself, quit Tapalight, unplug the keypad, plug it in again and start Tapalight.";
    }
    const std::array<Record, kKeys> originals = assigned ? saved->originals : current;

    std::array<std::optional<Record>, kKeys> wanted;
    Lent lent;             // what is to be known as ours from now on
    bool lending = false;  // a control may be given a key that is not the user's own
    bool listed = assigned;  // and the file says so already
    std::optional<std::string> stuck;  // why a key of ours cannot be taken back
    std::array<std::optional<KeypadKey>, kKeys> leaving;  // what was lent and will be gone
    unsigned taken = 0;
    notice_.reset();
    for (int key = 0; key < kKeys; key++) {
        const Record &own = originals[key];
        const KeyWish &wish = wishes[key];
        const bool wished = !wish.keys.empty(), hears = has(wish.keys, neutralKey(key));
        const Record next = wantedRecord(key, wish, own);
        std::vector<KeypadKey> known{neutralKey(key)};
        if (assigned) known.insert(known.end(), saved->lent[key].begin(), saved->lent[key].end());
        const auto sent = std::ranges::find_if(known, [&](const auto &k) { return sends(current[key], k); });

        if (misread_[key] != current[key]) misread_[key].reset();
        // Where we know what we left there, another first layer is someone else's, though it may look like ours.
        if (current[key] == own) theirs_[key].reset();
        else if (given_[key] && !sameFirstLayer(current[key], *given_[key])) theirs_[key] = current[key];
        else if (theirs_[key]) theirs_[key] = current[key];  // however often they change it

        lending = lending || next != own;  // a neutral key may stay for a press under way
        for (const KeypadKey &k : wish.keys) {
            if (sends(own, k)) continue;
            lending = true;
            if (k == neutralKey(key)) continue;
            lent[key].push_back(k);
            listed = listed && has(known, k);
        }
        for (const KeypadKey &k : known)  // what may be there now
            if (k != neutralKey(key) && !has(lent[key], k) && (misread_[key] || sends(current[key], k)))
                lent[key].push_back(k);

        const bool ours = sent != known.end() && !theirs_[key];
        // Anything we did not put there was set by someone else: never overwrite it.
        if (current[key] != own && !(ours && current[key] == tl::lending(*sent, own)) && !misread_[key]) {
            const std::string name = std::string("The ") + kControlNames[key];
            given_[key].reset();
            if (lent_[key] && !sends(current[key], *lent_[key])) {
                replaced_.push_back(*lent_[key]);
                lent_[key].reset();
            }
            if (wished && hears && sends(current[key], neutralKey(key))) taken |= 1u << key;
            if (wished && sends(current[key], wish.now)) continue;  // it does what it is to do
            if (ours && !sends(own, *sent))  // but it still sends our key
                stuck = name + " still has Tapalight's temporary key, in an assignment that another program "
                               "has changed. Unplug the keypad and plug it in again. If that does not help, "
                               "set that key with a keypad configurator.";
            else if (wished && wantedRecord(key, wish, current[key]) != current[key])
                notice_ = name + " was given another assignment while Tapalight was using it, so its action is off. "
                                 "Quit Tapalight and start it again to use it.";
            continue;
        }
        // Exactly as an earlier run left it. Only at the first look: later it is this run's own.
        if (first && current[key] != own && sends(current[key], neutralKey(key))) left_ = true;
        if (wished && (hears || sends(next, neutralKey(key)))) taken |= 1u << key;
        if (next != current[key]) wanted[key] = next;
        // Taken away now, or gone from the keypad since it was given.
        if (!lent_[key] && ours && current[key] != own) lent_[key] = *sent;
        if (lent_[key] && (!sends(next, *lent_[key]) || !sends(current[key], *lent_[key])))
            leaving[key] = lent_[key];
    }

    // On disk before the first write. It holds an assigned state already at every later recheck.
    if (lending && !listed) saveKeys(file_, {true, originals, lent});

    for (int key = 0; key < kKeys; key++) {
        const KeyWish &wish = wishes[key];
        if (wanted[key]) {
            given_[key].reset();  // until it is seen to be there
            port.writeKey(key, *wanted[key], originals[key], wish.now);
            const Record written = port.readKey(key);
            if (written != *wanted[key]) {
                misread_[key] = written;  // or the next try would take it for someone else's
                throw PortError("Key " + std::to_string(key) + " did not change");
            }
            current[key] = written;
        } else if (current[key] != wantedRecord(key, wish, originals[key])) {
            continue;  // someone else's
        }
        given_[key] = current[key];
        if (leaving[key]) replaced_.push_back(*leaving[key]);
        lent_[key].reset();
        if (!wish.keys.empty()) lent_[key] = sends(current[key], wish.now) ? wish.now : neutralKey(key);
    }

    if (stuck) {  // the user's own record must stay on file
        if (!anyWish(wishes)) throw PortError(*stuck);
        notice_ = stuck;
        return taken;
    }
    if (!notice_) notice_ = setAside_;
    // Only once every restore is verified. A damaged file, now set aside, is replaced as well.
    if (!lending && (assigned || damaged)) saveKeys(file_, {false, originals, {}});
    return taken;
}

}  // namespace tl
