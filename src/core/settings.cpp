#include "core/settings.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <functional>

#include "core/files.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {

namespace fs = std::filesystem;

// Makes a folder and any above it that are missing. The path is in the \\?\ form that any length takes.
// Outside the unnamed namespace for a test.
bool makeFolders(const fs::path &folder) {
    const auto there = [&] {
        if (CreateDirectoryW(folder.c_str(), nullptr)) return true;
        const DWORD error = GetLastError();
        // A drive's root is refused with "access denied", not "already exists". With the separator it is the
        // root folder that is asked about, not the drive.
        std::wstring path = folder.native();
        if (!path.ends_with(L'\\')) path += L'\\';
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) return true;
        SetLastError(error);
        return false;
    };
    if (there()) return true;
    if (GetLastError() != ERROR_PATH_NOT_FOUND) return false;
    const size_t separator = folder.native().find_last_of(L'\\');
    return separator != std::wstring::npos && separator > 0 && makeFolders(folder.native().substr(0, separator)) &&
           there();
}

namespace {

constexpr std::wstring_view kHookFileName = L"tapalight-hook.exe";
constexpr std::wstring_view kViaCmd = L"cmd /d /c ";

std::string name(const fs::path &file) { return utf8(file.native()); }

[[noreturn]] void unchanged(const fs::path &file, const std::string &why) {
    throw SettingsError("Could not change " + name(file) + ": " + why);
}

std::string windowsError() { return "Windows error " + std::to_string(GetLastError()) + "."; }

// The full path in the form Windows takes at any length, with or without its LongPathsEnabled setting.
// Every file call here uses this form; messages keep the path as it was given.
fs::path anyLength(const fs::path &file) {
    if (file.native().starts_with(L"\\\\?\\")) return file;
    const DWORD size = GetFullPathNameW(file.c_str(), 0, nullptr, nullptr);
    std::wstring full(size, L'\0');
    const DWORD length = size ? GetFullPathNameW(file.c_str(), size, full.data(), nullptr) : 0;
    if (length == 0 || length >= size) throw SettingsError(name(file) + " is not a usable path.");
    full.resize(length);
    if (full.starts_with(L"\\\\.\\")) return full;  // a device
    return full.starts_with(L"\\\\") ? L"\\\\?\\UNC\\" + full.substr(2) : L"\\\\?\\" + full;
}

// False only when there is certainly no file there; a folder is not one. Throws if it cannot be told.
bool present(const fs::path &file) {
    const DWORD attributes = GetFileAttributesW(anyLength(file).c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) return !(attributes & FILE_ATTRIBUTE_DIRECTORY);
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_NAME ||
        error == ERROR_INVALID_DRIVE)
        return false;
    throw SettingsError(name(file) + " could not be read: Windows error " + std::to_string(error) + ".");
}

// Where Windows ends up on opening a path, every link followed. Nothing if there is nothing there.
std::optional<std::wstring> finalPath(const fs::path &file, const fs::path &path) {
    const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_BACKUP_SEMANTICS, nullptr);  // that flag lets a folder be opened
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return std::nullopt;
        unchanged(file, "it is a link that cannot be followed. " + windowsError());
    }
    std::wstring result(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(handle, result.data(), static_cast<DWORD>(result.size()),
                                                   FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    const std::string error = windowsError();
    CloseHandle(handle);
    if (length == 0 || length >= result.size()) unchanged(file, "where its link leads cannot be told. " + error);
    result.resize(length);
    return result;
}

bool isLink(const fs::path &file, const fs::path &path) {
    std::error_code error;
    const fs::file_status status = fs::symlink_status(path, error);
    if (error && status.type() != fs::file_type::not_found) unchanged(file, "it cannot be examined.");
    return fs::is_symlink(status);
}

// Where the settings really are: a symbolic link is followed, so that the link itself stays. Windows says
// where it leads; only a link to a file that is not there yet is walked by hand.
fs::path linkTarget(const fs::path &file) {
    fs::path target = anyLength(file);
    for (int hops = 0; hops < 63; ++hops) {
        if (!isLink(file, target)) return target;
        if (const auto there = finalPath(file, target)) return *there;

        std::error_code error;
        const fs::path next = fs::read_symlink(target, error);
        if (error || next.empty()) unchanged(file, "it is a link that cannot be followed.");
        if (next.is_absolute()) {
            target = anyLength(next);
            continue;
        }
        // A relative link starts from the folder that really holds it, which the path to it may not name.
        const auto folder = finalPath(file, target.parent_path());
        if (!folder) unchanged(file, "it is a link that cannot be followed.");
        std::wstring plain = *folder;
        if (plain.starts_with(L"\\\\?\\UNC\\")) plain.replace(0, 8, L"\\\\");
        else if (plain.starts_with(L"\\\\?\\")) plain.erase(0, 4);
        target = anyLength(fs::path(plain) / next);
    }
    unchanged(file, "it is a link that leads back to itself.");
}

struct Document {
    std::string bytes;  // as on the disk
    Json root;
    bool windowsLines = false;
};

Json *member(Json &object, std::string_view key) {
    return object.kind == Json::Kind::Object ? object.find(key) : nullptr;
}

// Everything the editing below relies on: "hooks", if there, is an object of arrays of groups, and each
// group is an object whose "hooks" is an array of objects.
bool expectedShape(Json &root) {
    if (root.kind != Json::Kind::Object) return false;
    Json *hooks = root.find("hooks");
    if (!hooks) return true;
    if (hooks->kind != Json::Kind::Object) return false;
    for (auto &[event, groups] : hooks->members) {
        if (groups.kind != Json::Kind::Array) return false;
        for (Json &group : groups.items) {
            const Json *list = member(group, "hooks");
            if (!list || list->kind != Json::Kind::Array) return false;
            for (const Json &hook : list->items)
                if (hook.kind != Json::Kind::Object) return false;
        }
    }
    return true;
}

// Nothing if there is no such file. `file` is what to open, `shown` what messages call it.
std::optional<Document> read(const fs::path &file, const fs::path &shown, bool shareWrite = false) {
    std::optional<std::string> bytes;
    try {
        bytes = readFile(file, shareWrite);
    } catch (const FileError &) {
        throw SettingsError(name(shown) + " could not be read safely, so it was not changed: it cannot be opened.");
    }
    if (!bytes) return std::nullopt;

    std::string_view text = *bytes;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    auto root = parseJson(text);
    if (!root)
        throw SettingsError(name(shown) + " could not be read safely, so it was not changed: it is not strict JSON "
                                         "in UTF-8.");
    if (!expectedShape(*root)) throw SettingsError(name(shown) + " is not laid out as expected, so it was not changed.");
    const bool windowsLines = text.find("\r\n") != std::string_view::npos;
    return Document{std::move(*bytes), std::move(*root), windowsLines};
}

// .NET's char.IsWhiteSpace, which 0.1.0 trimmed commands with.
bool space(wchar_t c) {
    return (c >= 9 && c <= 13) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

bool isOurs(Json &hook) {
    const Json *value = member(hook, "command");
    if (!value || value->kind != Json::Kind::String) return false;
    const std::wstring text = wide(value->text);
    std::wstring_view command = text;
    while (!command.empty() && space(command.front())) command.remove_prefix(1);
    while (!command.empty() && space(command.back())) command.remove_suffix(1);
    if (command.starts_with(kViaCmd)) command.remove_prefix(kViaCmd.size());
    if (command.starts_with(L'"')) {
        const size_t end = command.find(L'"', 1);
        if (end == std::wstring_view::npos) return false;
        command = command.substr(1, end - 1);
    } else {
        for (const Tool *tool : allTools()) {
            const std::wstring argument = L" " + wide(tool->hook->id);
            if (!tool->shellCommand || !command.ends_with(argument)) continue;
            command.remove_suffix(argument.size());
            break;
        }
    }

    // The file name: what follows the last separator, or the drive.
    const size_t separator = command.find_last_of(L"\\/");
    if (separator != std::wstring_view::npos) command.remove_prefix(separator + 1);
    else if (command.size() >= 2 && command[1] == L':') command.remove_prefix(2);
    return std::equal(command.begin(), command.end(), kHookFileName.begin(), kHookFileName.end(),
                      [](wchar_t a, wchar_t b) { return (a >= L'A' && a <= L'Z' ? a - L'A' + L'a' : a) == b; });
}

// Takes out our hook objects, and groups or events only if that emptied them.
bool removeOurs(Json &root) {
    Json *hooks = root.find("hooks");
    if (!hooks) return false;
    bool changed = false;
    for (auto event = hooks->members.begin(); event != hooks->members.end();) {
        std::vector<Json> &groups = event->second.items;
        bool touched = false;
        for (auto group = groups.begin(); group != groups.end();) {
            std::vector<Json> &list = group->find("hooks")->items;
            const auto ours = [](Json &hook) { return isOurs(hook); };
            const auto kept = std::stable_partition(list.begin(), list.end(), std::not_fn(ours));
            const bool found = kept != list.end();
            list.erase(kept, list.end());
            touched = touched || found;
            group = found && list.empty() ? groups.erase(group) : group + 1;
        }
        changed = changed || touched;
        event = touched && groups.empty() ? hooks->members.erase(event) : event + 1;
    }
    if (changed && hooks->members.empty()) std::erase_if(root.members, [](const auto &m) { return m.first == "hooks"; });
    return changed;
}

Json object() {
    Json json;
    json.kind = Json::Kind::Object;
    return json;
}

Json array() {
    Json json;
    json.kind = Json::Kind::Array;
    return json;
}

// The member of that name, added at the end if there is none.
Json &ensure(Json &parent, std::string_view key, Json (*make)()) {
    if (Json *found = parent.find(key)) return *found;
    return parent.members.emplace_back(std::string(key), make()).second;
}

// Whether the file names our program anywhere, however it is laid out.
bool mentionsUs(const fs::path &file) {
    std::optional<std::string> bytes;
    try {
        bytes = readFile(anyLength(file));
    } catch (const FileError &) {
        throw SettingsError(name(file) + " could not be read: it cannot be opened.");
    }
    if (!bytes) return false;
    // In UTF-16 and UTF-32, told by their byte order marks, our ASCII name is spread out with zeros.
    const std::string_view start = std::string_view(*bytes).substr(0, 4);
    if (start.starts_with("\xFF\xFE") || start.starts_with("\xFE\xFF") || start == std::string_view("\0\0\xFE\xFF", 4))
        std::erase(*bytes, '\0');
    for (char &c : *bytes)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return bytes->find("tapalight-hook") != std::string::npos;
}

// Writes a whole file and flushes it to the disk. A file that was made but not written is removed.
bool write(const fs::path &file, std::string_view contents, DWORD disposition) {
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, disposition, FILE_ATTRIBUTE_NORMAL,
                                      nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(handle, contents.data(), static_cast<DWORD>(contents.size()), &written, nullptr) &&
              written == contents.size() && FlushFileBuffers(handle);
    DWORD error = ok ? 0 : GetLastError();
    if (!CloseHandle(handle) && ok) {
        ok = false;
        error = GetLastError();
    }
    if (!ok) {
        DeleteFileW(file.c_str());
        SetLastError(error);
    }
    return ok;
}

// Returns the backup's path.
fs::path backUp(const fs::path &file, const fs::path &target, std::string_view contents) {
    const std::string stamp = backupStamp();
    for (int n = 0;; ++n) {
        fs::path backup = target;
        backup += L".tapalight-" + wide(stamp) + (n ? L"-" + std::to_wstring(n) : std::wstring()) + L".bak";
        if (write(backup, contents, CREATE_NEW)) return backup;
        if (GetLastError() != ERROR_FILE_EXISTS) unchanged(file, "a backup could not be written. " + windowsError());
    }
}

// A file of ours that is removed unless it is wanted after all: the temporary file unless it has taken the
// settings file's place, and the backup unless the settings file was replaced.
struct Unwanted {
    fs::path path;
    bool made = false;
    ~Unwanted() {
        if (made) DeleteFileW(path.c_str());
    }
};

void replace(const fs::path &file, const std::function<bool(Json &)> &change) {
    const fs::path target = linkTarget(file);
    std::optional<Document> before = read(target, file);
    Json root = before ? std::move(before->root) : object();
    if (!change(root)) return;

    const std::string_view newline = !before || before->windowsLines ? "\r\n" : "\n";
    const std::string after = writeJson(root, newline) + std::string(newline);

    if (!makeFolders(target.parent_path())) unchanged(file, "its folder could not be made. " + windowsError());
    Unwanted temporary{target};
    temporary.path += L".tapalight.tmp";
    if (!write(temporary.path, after, CREATE_ALWAYS)) unchanged(file, windowsError());
    temporary.made = true;

    const auto changed = [&] { return SettingsError(name(file) + " changed while being edited. Try again."); };
    Unwanted backup{};
    DWORD flags = MOVEFILE_WRITE_THROUGH;
    if (before) {
        backup.path = backUp(file, target, before->bytes);
        backup.made = true;
        // Compared last of all, right before the replace. What another program saves between the two is lost:
        // accepted, because the replace must be atomic, and Windows has none that hands back what it displaced.
        std::optional<std::string> now;
        try {
            now = readFile(target);
        } catch (const FileError &) {
            unchanged(file, "it cannot be read again.");
        }
        if (now != before->bytes) throw changed();
        flags |= MOVEFILE_REPLACE_EXISTING;
    }
    // Without that flag, a file another program has made meanwhile is left as it is.
    if (!MoveFileExW(temporary.path.c_str(), target.c_str(), flags)) {
        if (GetLastError() == ERROR_ALREADY_EXISTS) throw changed();
        unchanged(file, windowsError());
    }
    temporary.made = false;
    backup.made = false;
}

}  // namespace

std::string (*backupStamp)() = [] {
    SYSTEMTIME now;
    GetLocalTime(&now);
    char text[32];
    std::snprintf(text, sizeof text, "%04u%02u%02u-%02u%02u%02u%03u", now.wYear, now.wMonth, now.wDay, now.wHour,
                  now.wMinute, now.wSecond, now.wMilliseconds);
    return std::string(text);
};

void editSettings(const fs::path &file, const std::function<bool(Json &)> &change) {
    try {
        replace(file, change);
    } catch (const SettingsError &) {
        throw;
    } catch (const std::exception &e) {
        unchanged(file, e.what());
    }
}

void connectHooks(const fs::path &file, const Tool &tool, const fs::path &hookExe) {
    // Half a surrogate pair cannot be written as UTF-8: the hooks would name some other program.
    for (size_t i = 0; i < hookExe.native().size(); ++i) {
        const wchar_t c = hookExe.native()[i];
        if (c < 0xD800 || c > 0xDFFF) continue;
        if (c <= 0xDBFF && i + 1 < hookExe.native().size() && hookExe.native()[i + 1] >= 0xDC00 &&
            hookExe.native()[i + 1] <= 0xDFFF) {
            ++i;
            continue;
        }
        throw SettingsError("The hooks cannot name the program at " + name(hookExe) +
                            ": its path has a character that cannot be written.");
    }
    editSettings(file, [&](Json &root) {
        removeOurs(root);
        Json &hooks = ensure(root, "hooks", object);
        for (const std::string_view event : tool.events) {
            Json list = array();
            list.items.push_back(tool.entry(hookExe.native(), event));
            Json group = object();
            group.members.emplace_back("hooks", std::move(list));
            ensure(hooks, event, array).items.push_back(std::move(group));
        }
        return true;
    });
}

void disconnectHooks(const fs::path &file) {
    try {
        // A file that never mentions our program holds nothing to remove, however it is laid out.
        if (present(file) && mentionsUs(file)) editSettings(file, removeOurs);
    } catch (const SettingsError &) {
        throw;
    } catch (const std::exception &e) {
        unchanged(file, e.what());
    }
}

std::pair<Link, std::string> linkState(const fs::path &file) {
    try {
        if (!present(file)) return {Link::NotConnected, {}};
        // Only looking: the tool that owns the file must still be able to save it.
        auto document = read(anyLength(file), file, true);
        return {document && removeOurs(document->root) ? Link::Connected : Link::NotConnected, {}};
    } catch (const SettingsError &e) {
        return {Link::Problem, e.what()};
    } catch (const std::exception &e) {
        return {Link::Problem, name(file) + " could not be read: " + e.what()};
    }
}

std::vector<HookPlace> ourHooks(const fs::path &file) {
    std::vector<HookPlace> places;
    try {
        if (!present(file)) return places;
        // Only looking, as above.
        auto document = read(anyLength(file), file, true);
        Json *hooks = document ? document->root.find("hooks") : nullptr;
        if (!hooks) return places;
        for (auto &[event, groups] : hooks->members)
            for (size_t group = 0; group < groups.items.size(); group++) {
                std::vector<Json> &list = groups.items[group].find("hooks")->items;
                for (size_t hook = 0; hook < list.size(); hook++)
                    if (isOurs(list[hook])) places.push_back({event, group, hook});
            }
    } catch (const SettingsError &) {
        throw;
    } catch (const std::exception &e) {
        throw SettingsError(name(file) + " could not be read: " + e.what());
    }
    return places;
}

fs::path settingsFile(const Tool &tool, const Env &env, const fs::path &home) {
    const auto folder = env(tool.variable);
    const bool set = folder && !std::all_of(folder->begin(), folder->end(), space);
    std::wstring path = set ? *folder : (home / tool.folder).native();
    // Not path's own joining, which leaves "C:" drive-relative: 0.1.0 put a separator after that too.
    if (!path.ends_with(L'\\') && !path.ends_with(L'/')) path += L'\\';
    return path + tool.file;
}

}  // namespace tl
