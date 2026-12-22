#include "core/settings.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <functional>

#include "core/files.h"
#include "core/settings_seam.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {

namespace fs = std::filesystem;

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

std::wstring withoutPrefix(const std::wstring &path) {
    if (path.starts_with(L"\\\\?\\UNC\\")) return L"\\\\" + path.substr(8);
    return path.starts_with(L"\\\\?\\") ? path.substr(4) : path;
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
        target = anyLength(fs::path(withoutPrefix(*folder)) / next);
    }
    unchanged(file, "it is a link that leads back to itself.");
}

// Makes a folder and any above it that are missing. The path is in the form of anyLength.
bool makeFolders(const fs::path &folder) {
    const auto made = [&] {
        return CreateDirectoryW(folder.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
    };
    if (made()) return true;
    if (GetLastError() != ERROR_PATH_NOT_FOUND) return false;
    const size_t separator = folder.native().find_last_of(L'\\');
    return separator != std::wstring::npos && separator > 0 && makeFolders(folder.native().substr(0, separator)) &&
           made();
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
std::optional<Document> read(const fs::path &file, const fs::path &shown) {
    std::optional<std::string> bytes;
    try {
        bytes = readFile(file);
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
    } else if (command.ends_with(L" codex")) {
        command.remove_suffix(6);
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
bool write(const fs::path &file, std::string_view contents) {
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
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

// The temporary file, removed unless it has taken another file's place.
struct Temporary {
    fs::path path;
    bool made = false;
    ~Temporary() {
        if (made) DeleteFileW(path.c_str());
    }
};

void writeTemporary(const fs::path &file, const fs::path &target, std::string_view contents, Temporary &temporary) {
    temporary.path = target;
    temporary.path += L".tapalight.tmp";
    if (!write(temporary.path, contents)) unchanged(file, windowsError());
    temporary.made = true;
}

bool taken(const fs::path &path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// A backup name nothing has: ReplaceFileW would overwrite a file of that name.
fs::path unusedBackup(const fs::path &file, const fs::path &target) {
    const std::wstring stamp = wide(backupStamp());
    for (int n = 0;; ++n) {
        fs::path backup = target;
        backup += L".tapalight-" + stamp + (n ? L"-" + std::to_wstring(n) : std::wstring()) + L".bak";
        if (taken(backup)) continue;
        if (GetLastError() != ERROR_FILE_NOT_FOUND) unchanged(file, "a backup cannot be made. " + windowsError());
        return backup;
    }
}

std::string shown(const fs::path &path) { return utf8(withoutPrefix(path.native())); }

// Nothing if the file cannot be read.
std::optional<std::string> readIfPossible(const fs::path &file) {
    try {
        return readFile(file);
    } catch (const FileError &) {
        return std::nullopt;
    }
}

SettingsError changedMeanwhile(const fs::path &file) {
    return SettingsError(name(file) + " changed while being edited. Try again.");
}

// Replaces `target`, which becomes `backup`. A failure leaves the settings file under its own name, or says
// where it is.
void swapIn(const fs::path &file, const fs::path &target, Temporary &temporary, const fs::path &backup) {
    if (seam::replaceFile(target.c_str(), temporary.path.c_str(), backup.c_str())) {
        temporary.made = false;
        return;
    }
    const std::string error = "Windows error " + std::to_string(GetLastError()) + ".";
    // It can fail having renamed the settings file already: that is undone, never over another file.
    if (taken(backup) && !MoveFileExW(backup.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
        unchanged(file, error + " Its content is now in " + shown(backup) + ".");
    unchanged(file, error);
}

// Another program saved between the last check and the replace, so its version is now in `backup`, which is
// kept. A copy of it takes the settings file's place again, unless something newer is already there.
[[noreturn]] void putBack(const fs::path &file, const fs::path &target, const fs::path &backup,
                          const std::string &ours) {
    std::string where = " The other program's version is in " + shown(backup) + ".";
    try {
        const auto theirs = readIfPossible(backup);
        if (theirs && readIfPossible(target) == ours) {
            Temporary copy;
            writeTemporary(file, target, *theirs, copy);
            const fs::path aside = unusedBackup(file, target);
            swapIn(file, target, copy, aside);
            // What was moved aside is our own text, unless yet another save came in: then it is kept too.
            if (readIfPossible(aside) == ours) DeleteFileW(aside.c_str());
            else where += " A still newer one is in " + shown(aside) + ".";
        }
    } catch (const SettingsError &e) {
        where += std::string(" It could not be put back: ") + e.what();
    }
    throw SettingsError(name(file) + " changed while being edited. Try again." + where);
}

void replace(const fs::path &file, const std::function<bool(Json &)> &change) {
    const fs::path target = linkTarget(file);
    std::optional<Document> before = read(target, file);
    Json root = before ? std::move(before->root) : object();
    if (!change(root)) return;

    const std::string_view newline = !before || before->windowsLines ? "\r\n" : "\n";
    const std::string after = writeJson(root, newline) + std::string(newline);

    if (!makeFolders(target.parent_path())) unchanged(file, "its folder could not be made. " + windowsError());
    Temporary temporary;
    writeTemporary(file, target, after, temporary);

    if (!before) {
        // A file another program has made meanwhile is left as it is.
        if (!MoveFileExW(temporary.path.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) {
            if (GetLastError() == ERROR_ALREADY_EXISTS) throw changedMeanwhile(file);
            unchanged(file, windowsError());
        }
        temporary.made = false;
        return;
    }

    const DWORD attributes = GetFileAttributesW(target.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
        unchanged(file, "it is read-only.");
    const fs::path backup = unusedBackup(file, target);
    std::optional<std::string> now;
    try {
        now = readFile(target);
    } catch (const FileError &) {
        unchanged(file, "it cannot be read again.");
    }
    if (now != before->bytes) throw changedMeanwhile(file);
    swapIn(file, target, temporary, backup);
    // The backup is what was really replaced. If that is not what was edited, the edit is undone.
    if (readIfPossible(backup) != before->bytes) putBack(file, target, backup, after);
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

namespace seam {

bool (*replaceFile)(const wchar_t *, const wchar_t *, const wchar_t *) =
    [](const wchar_t *target, const wchar_t *replacement, const wchar_t *backup) {
        return ReplaceFileW(target, replacement, backup, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr) != 0;
    };

}  // namespace seam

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
            list.items.push_back(tool.entry(hookExe.native()));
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
        auto document = read(anyLength(file), file);
        return {document && removeOurs(document->root) ? Link::Connected : Link::NotConnected, {}};
    } catch (const SettingsError &e) {
        return {Link::Problem, e.what()};
    } catch (const std::exception &e) {
        return {Link::Problem, name(file) + " could not be read: " + e.what()};
    }
}

fs::path settingsFile(const Tool &tool, const Env &env, const fs::path &home) {
    const auto folder = env(tool.variable);
    const bool set = folder && !std::all_of(folder->begin(), folder->end(), space);
    return (set ? fs::path(*folder) : home / tool.folder) / tool.file;
}

}  // namespace tl
