#include "core/keypad_keys.h"

#include <algorithm>
#include <string>
#include <utility>

#include "core/json.h"
#include "core/text.h"

namespace tl {
namespace {

namespace fs = std::filesystem;

struct SavedKeys {
    bool assigned;  // a neutral key of ours may still be on the keypad
    std::array<Record, kKeys> originals;
};

// Nothing unless there are a flag and exactly six whole records.
std::optional<SavedKeys> parseKeys(const std::string &text) {
    auto root = parseJson(text);
    if (!root) return std::nullopt;
    const Json *assigned = root->find("Assigned"), *records = root->find("Records");
    if (!assigned || assigned->kind != Json::Kind::Bool || !isArray(records, kKeys)) return std::nullopt;
    SavedKeys saved{assigned->boolean, {}};
    for (int key = 0; key < kKeys; key++)
        if (!fromHex(records->items[key], saved.originals[key].data(), saved.originals[key].size())) return std::nullopt;
    return saved;
}

void saveKeys(const fs::path &file, const SavedKeys &saved) {
    Json assigned;
    assigned.kind = Json::Kind::Bool;
    assigned.boolean = saved.assigned;
    Json records = jsonArray();
    for (const Record &record : saved.originals)
        records.items.push_back(jsonString(toHex(record.data(), record.size())));
    Json root;
    root.kind = Json::Kind::Object;
    root.members = {{"Assigned", assigned}, {"Records", records}};
    writeFile(file, writeJson(root, "\n"));
}

// Whether the wish needs the neutral key: not if the user's own assignment already sends the media key.
bool needsNeutral(const KeyWish &wish, const Record &own) {
    constexpr uint8_t kMediaMode = 0x03;
    return wish.take && !(wish.media && own[0x10] == kMediaMode && own[0x14] == *wish.media);
}

}  // namespace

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

unsigned KeypadKeys::apply(LedPort &port, const KeyWishes &wishes) {
    std::array<Record, kKeys> current;
    for (int key = 0; key < kKeys; key++) {
        current[key] = port.readKey(key);
        if (port.readKey(key) != current[key])
            throw PortError("Key " + std::to_string(key) + " could not be read reliably");
    }

    const auto text = readFile(file_);
    const auto saved = text ? parseKeys(*text) : std::nullopt;
    const bool damaged = text && !saved;
    if (damaged) {
        for (int key = 0; key < kKeys; key++)
            if (current[key] == neutral(key, current[key]))  // perhaps ours, and what it replaced is lost
                throw Damaged("Your saved key assignments are damaged. Unplug the keypad, delete " +
                              utf8(file_.native()) + ", then plug it in again.");
        keepCopy(file_, *text);
    }

    // Not assigned: what the keypad holds is the user's own, a neutral key included.
    const bool assigned = saved && saved->assigned;
    const std::array<Record, kKeys> originals = assigned ? saved->originals : current;

    std::array<std::optional<Record>, kKeys> wanted;
    bool lending = false;  // a control is to have a neutral key that is not the user's own
    std::optional<std::string> stuck;  // why a neutral key of ours cannot be taken back
    unsigned taken = 0;
    notice_.reset();
    for (int key = 0; key < kKeys; key++) {
        const Record &own = originals[key], ours = neutral(key, own);
        const bool take = needsNeutral(wishes[key], own);
        lending = lending || (take && ours != own);
        if (misread_[key] != current[key]) misread_[key].reset();
        // Anything we did not put there was set by someone else: never overwrite it.
        if (current[key] != own && current[key] != ours && !misread_[key]) {
            const std::string name = std::string("The ") + kControlNames[key];
            if (current[key] == neutral(key, current[key])) {  // but it still sends our key
                if (take) taken |= 1u << key;
                else if (ours != own)
                    stuck = name + " still has Tapalight's temporary key, in an assignment that another program "
                                   "has changed. Unplug the keypad and plug it in again. If that does not help, "
                                   "set that key with a keypad configurator.";
            } else if (needsNeutral(wishes[key], current[key])) {
                notice_ = name + " was given another assignment while Tapalight was using it, so its action is off. "
                                 "Quit Tapalight and start it again to use it.";
            }
            continue;
        }
        if (take) taken |= 1u << key;
        const Record &next = take ? ours : own;
        if (next != current[key]) wanted[key] = next;
    }

    // On disk before the first write. It holds an assigned state already at every later recheck.
    if (lending && !assigned) saveKeys(file_, {true, originals});

    for (int key = 0; key < kKeys; key++) {
        if (!wanted[key]) continue;
        port.writeKey(key, *wanted[key], originals[key]);
        const Record written = port.readKey(key);
        if (written != *wanted[key]) {
            misread_[key] = written;  // or the next try would take it for someone else's
            throw PortError("Key " + std::to_string(key) + " did not change");
        }
    }

    if (stuck) {  // the user's own record must stay on file
        if (!std::ranges::any_of(wishes, &KeyWish::take)) throw PortError(*stuck);
        notice_ = stuck;
        return taken;
    }
    // Only once every restore is verified. A damaged file, now set aside, is replaced as well.
    if (!lending && (assigned || damaged)) saveKeys(file_, {false, originals});
    return taken;
}

}  // namespace tl
