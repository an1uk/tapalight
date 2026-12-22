#include "core/lighting.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "core/json.h"
#include "core/text.h"

namespace tl {
namespace {

namespace fs = std::filesystem;

constexpr const wchar_t *kState = L"lighting2.json", *kOldState = L"lighting.json", *kLooks = L"looks.json";
constexpr std::string_view kDigits = "0123456789ABCDEF";

[[noreturn]] void cannot(const char *what, const fs::path &file) {
    throw FileError(std::string("Cannot ") + what + " " + utf8(file.native()));
}

// Nothing if there is no such file.
std::optional<std::string> readFile(const fs::path &file) {
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return std::nullopt;
        cannot("read", file);
    }
    std::string text;
    char buffer[4096];
    DWORD count = 0;
    BOOL ok;
    while ((ok = ReadFile(handle, buffer, sizeof buffer, &count, nullptr)) && count > 0) text.append(buffer, count);
    CloseHandle(handle);
    if (!ok) cannot("read", file);
    return text;
}

// Replaces the file as a whole, and returns only when the new contents are on the disk.
void writeFile(const fs::path &file, const std::string &text) {
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) cannot("write", file);
    fs::path temp = file;
    temp += L".tmp";
    HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) cannot("write", file);
    DWORD written = 0;
    bool ok = WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
              written == text.size() && FlushFileBuffers(handle);
    ok = CloseHandle(handle) && ok;
    ok = ok && MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) {
        DeleteFileW(temp.c_str());
        cannot("write", file);
    }
}

std::string toHex(const uint8_t *data, size_t size) {
    std::string out;
    for (size_t i = 0; i < size; i++) {
        out += kDigits[data[i] >> 4];
        out += kDigits[data[i] & 15];
    }
    return out;
}

// False unless the value is a string of exactly 2 * size hex digits.
bool fromHex(const Json &value, uint8_t *data, size_t size) {
    if (value.kind != Json::Kind::String || value.text.size() != 2 * size) return false;
    for (size_t i = 0; i < value.text.size(); i++) {
        char c = value.text[i];
        if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
        const size_t digit = kDigits.find(c);
        if (digit == std::string_view::npos) return false;
        data[i / 2] = static_cast<uint8_t>(data[i / 2] << 4 | digit);
    }
    return true;
}

bool isArray(const Json *value, size_t size) {
    return value && value->kind == Json::Kind::Array && value->items.size() == size;
}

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

Json jsonString(std::string text) {
    Json value;
    value.kind = Json::Kind::String;
    value.text = std::move(text);
    return value;
}

Json jsonArray() {
    Json value;
    value.kind = Json::Kind::Array;
    return value;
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

// Renames a damaged file to a name not yet taken, so that nothing it held is lost.
void setAside(const fs::path &file) {
    for (int n = 1; n <= 1000; n++) {
        fs::path aside = file;
        aside += L".damaged-" + std::to_wstring(n);
        if (MoveFileExW(file.c_str(), aside.c_str(), 0)) return;
        if (GetLastError() != ERROR_ALREADY_EXISTS) break;
    }
    cannot("set aside", file);
}

}  // namespace

LightingStore::LightingStore(fs::path folder) : folder_(std::move(folder)) {}

fs::path LightingStore::location() const { return folder_ / kState; }

std::optional<Saved> LightingStore::load() {
    const fs::path old = folder_ / kOldState;
    if (const auto text = readFile(location())) {
        auto saved = parseNew(*text);
        if (!saved) throw Damaged(utf8(location().native()));
        // A takeover cut short leaves the old file behind. 0.1.0 must not find it beside our colours.
        const auto left = readFile(old);
        if (left && parseOld(*left) && !DeleteFileW(old.c_str())) cannot("remove", old);
        return saved;
    }
    const auto text = readFile(old);
    if (!text) return std::nullopt;
    auto saved = parseOld(*text);
    if (!saved) throw Damaged(utf8(old.native()));
    save(*saved);
    if (!DeleteFileW(old.c_str())) cannot("remove", old);
    return saved;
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

void LightingStore::remember(Look look) {
    const fs::path file = folder_ / kLooks;
    const auto text = readFile(file);
    auto looks = text ? parseLooks(*text) : std::nullopt;
    if (looks && std::find(looks->begin(), looks->end(), look) != looks->end()) return;
    if (text && !looks) setAside(file);
    if (!looks) looks = defaultLooks();
    add(*looks, look);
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
        return saved && saved->painted;
    } catch (const Damaged &) {
        return true;
    } catch (const FileError &) {
        return true;
    }
}

void KeypadLights::apply(LedPort &port, std::optional<Look> look) {
    std::array<Record, kLeds> current;
    for (int led = 0; led < kLeds; led++) {
        current[led] = port.read(led);
        if (port.read(led) != current[led]) throw PortError("LED " + std::to_string(led) + " could not be read reliably");
    }

    std::optional<Saved> saved;
    try {
        saved = store_.load();
    } catch (const Damaged &damaged) {
        std::vector<Look> ours = store_.everWritten();
        ours.insert(ours.end(), configured_.begin(), configured_.end());
        for (const Record &record : current)
            for (Look each : ours)
                if (shows(record, each))
                    throw Damaged(std::string("Your saved lighting is damaged. Delete ") + damaged.what() +
                                  ", then unplug the keypad and plug it in again.");
    }

    const bool painted = saved && saved->painted;
    if (!look && !painted) return;

    // Not painted: what the keypad shows is the user's own, whatever its colour.
    Saved state = painted ? *saved : Saved{true, current, {}};

    std::array<std::optional<Record>, kLeds> wanted;
    for (int led = 0; led < kLeds; led++) {
        const Record &original = state.originals[led];
        auto &written = state.written[led];
        const auto recorded = [&](const Record &record) {
            return std::find(written.begin(), written.end(), record) != written.end();
        };
        // Anything we did not put there was set by someone else: never overwrite it.
        if (current[led] != original && !recorded(current[led])) continue;
        const Record next = look ? paint(original, *look) : original;
        if (next == current[led]) continue;
        wanted[led] = next;
        if (look && !recorded(next)) written.push_back(next);
    }

    if (look) {  // all of this is on disk before the first write
        store_.remember(*look);
        store_.save(state);
    }

    for (int led = 0; led < kLeds; led++) {
        if (!wanted[led]) continue;
        port.write(led, *wanted[led], state.originals[led]);
        if (port.read(led) != *wanted[led]) throw PortError("LED " + std::to_string(led) + " did not change");
    }

    if (!look) store_.save({false, state.originals, {}});  // only once every restore is verified
}

}  // namespace tl
