// HookSettingsTests of 0.1.0, ported one for one, and what the native version adds.
#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/files.h"
#include "core/json.h"
#include "core/settings.h"
#include "core/settings_seam.h"
#include "core/text.h"
#include "temp.h"
#include "tools/list.h"
#include "tools/tool.h"

using namespace tl;

namespace {

const fs::path kExe = L"C:\\Apps\\Tapalight\\tapalight-hook.exe";

constexpr std::string_view kOwn = R"({
  "theme": "dark ✓ café",
  "hooks": {
    "PreToolUse": [ { "matcher": "Bash", "hooks": [ { "type": "command", "command": "rtk hook" } ] } ],
    "Stop": [ { "hooks": [ { "type": "command", "command": "C:\\mine\\not-tapalight-hook.exe" } ] } ]
  }
})";

const Tool &claudeTool() {
    const Tool *tool = findTool("claude");
    REQUIRE(tool);
    return *tool;
}

const Tool &codexTool() {
    const Tool *tool = findTool("codex");
    REQUIRE(tool);
    return *tool;
}

void connect(const fs::path &file, const Tool &tool, const fs::path &exe = kExe) { tool.connect(file, tool, exe); }
void disconnect(const fs::path &file) { claudeTool().disconnect(file); }
bool connected(const fs::path &file) { return claudeTool().linkState(file).first == Link::Connected; }

Json parsed(std::string_view text) {
    auto json = parseJson(text);
    REQUIRE(json);
    return std::move(*json);
}

// The same values, whatever the layout.
bool same(std::string_view a, std::string_view b) { return writeJson(parsed(a), "\n") == writeJson(parsed(b), "\n"); }

// The member or element along a path such as "hooks/Stop/0/hooks/0/command".
Json at(const fs::path &file, std::string_view route) {
    Json node = parsed(get(file));
    while (!route.empty()) {
        const size_t slash = route.find('/');
        const std::string step(route.substr(0, slash));
        route = slash == std::string_view::npos ? std::string_view() : route.substr(slash + 1);
        if (node.kind == Json::Kind::Array) {
            const size_t index = std::stoul(step);
            REQUIRE(index < node.items.size());
            node = Json(node.items[index]);
        } else {
            REQUIRE(node.find(step));
            node = Json(*node.find(step));
        }
    }
    return node;
}

// The names of the files and folders directly inside a folder.
std::vector<std::wstring> names(const fs::path &folder) {
    std::vector<std::wstring> found;
    for (const auto &entry : fs::directory_iterator(folder)) found.push_back(entry.path().filename().native());
    std::sort(found.begin(), found.end());
    return found;
}

std::vector<fs::path> backups(const fs::path &folder) {
    std::vector<fs::path> found;
    for (const auto &name : names(folder))
        if (name.ends_with(L".bak")) found.push_back(folder / name);
    return found;
}

// The message of the SettingsError that the action throws, or "" if it throws none.
template <class F> std::string refusal(F action) {
    try {
        action();
    } catch (const SettingsError &e) {
        return e.what();
    }
    return {};
}

fs::path programFolder() {
    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(nullptr, path, 32768);
    REQUIRE(length > 0 && length < 32768);
    return fs::path(path).parent_path();
}

// Runs a command line, with the text on its standard input, and waits for it.
bool run(std::wstring commandLine, std::string_view input) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &inherit, 0)) return false;
    SetHandleInformation(write, HANDLE_FLAG_INHERIT, 0);
    const HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW start{};
    start.cb = sizeof start;
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = read;
    start.hStdOutput = nul;
    start.hStdError = nul;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                        nullptr, nullptr, &start, &process);
    CloseHandle(read);
    CloseHandle(nul);
    bool exited = false;
    if (started) {
        DWORD written = 0;
        WriteFile(write, input.data(), static_cast<DWORD>(input.size()), &written, nullptr);
    }
    CloseHandle(write);
    if (started) {
        exited = WaitForSingleObject(process.hProcess, 60000) == WAIT_OBJECT_0;
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    return exited;
}

std::wstring base64(std::wstring_view text) {
    const auto *bytes = reinterpret_cast<const unsigned char *>(text.data());
    const size_t size = text.size() * sizeof(wchar_t);
    const char *digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::wstring out;
    for (size_t i = 0; i < size; i += 3) {
        unsigned group = static_cast<unsigned>(bytes[i]) << 16;
        if (i + 1 < size) group |= static_cast<unsigned>(bytes[i + 1]) << 8;
        if (i + 2 < size) group |= bytes[i + 2];
        out += digits[group >> 18];
        out += digits[(group >> 12) & 63];
        out += i + 1 < size ? digits[(group >> 6) & 63] : '=';
        out += i + 2 < size ? digits[group & 63] : '=';
    }
    return out;
}

// Connects a copy of the real hook in such a folder, and runs the written command under both shells.
void runsUnderBothShells(const wchar_t *folderName) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json", folder = dir.path / folderName;
    fs::create_directories(folder);
    const fs::path exe = folder / L"tapalight-hook.exe";
    fs::copy_file(programFolder() / L"tapalight-hook.exe", exe);
    connect(file, codexTool(), exe);
    const std::wstring line = wide(at(file, "hooks/Stop/0/hooks/0/commandWindows").text);

    const std::wstring commands[] = {
        L"cmd.exe /c \"" + line + L"\"",
        L"powershell.exe -NoProfile -EncodedCommand " + base64(line + L"; exit $LASTEXITCODE"),
    };
    WSADATA wsa;
    REQUIRE(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    for (const std::wstring &command : commands) {
        const SOCKET socket_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        REQUIRE(socket_ != INVALID_SOCKET);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // port 0: any free one
        int length = sizeof address;
        REQUIRE(bind(socket_, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0);
        REQUIRE(getsockname(socket_, reinterpret_cast<sockaddr *>(&address), &length) == 0);

        wchar_t before[16];
        const DWORD had = GetEnvironmentVariableW(L"TAPALIGHT_PORT", before, 16);
        SetEnvironmentVariableW(L"TAPALIGHT_PORT", std::to_wstring(ntohs(address.sin_port)).c_str());
        const bool exited = run(command, "{\"hook_event_name\":\"Stop\",\"session_id\":\"s\"}");
        SetEnvironmentVariableW(L"TAPALIGHT_PORT", had > 0 && had < 16 ? before : nullptr);
        CHECK(exited);

        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(socket_, &ready);
        timeval wait{3, 0};
        CHECK(select(0, &ready, nullptr, nullptr, &wait) == 1);
        closesocket(socket_);
    }
    WSACleanup();

    disconnect(file);
    CHECK(!connected(file));
}

void ignoredByDisconnect(std::string_view text) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, text);
    disconnect(file);
    CHECK(get(file) == text);
}

void refusedAndLeftAlone(std::string_view text) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, text);
    CHECK_THROWS(connect(file, claudeTool()), SettingsError);
    CHECK_THROWS(disconnect(file), SettingsError);
    CHECK(get(file) == text);
    CHECK(names(dir.path).size() == 1);
}

void golden(const std::wstring &folder, std::string_view command) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    connect(file, codexTool(), L"C:\\Apps\\" + folder + L"\\tapalight-hook.exe");
    CHECK(at(file, "hooks/Stop/0/hooks/0/command").text == command);
    CHECK(at(file, "hooks/Stop/0/hooks/0/commandWindows").text == command);
}

std::string fixedStamp() { return "20260102-030405006"; }

// The form of a full path that Windows takes at any length, for the test's own file calls.
fs::path anyLength(const fs::path &path) { return fs::path(L"\\\\?\\" + path.native()); }

fs::path savedMeanwhile;  // the file another program saves while the backup is being written

std::string stampAndSave() {
    put(savedMeanwhile, "{\"someone\":\"else\"}");
    return fixedStamp();
}

HANDLE lockedMeanwhile = INVALID_HANDLE_VALUE;  // another program opens the file exclusively

std::string stampAndLock() {
    lockedMeanwhile = CreateFileW(savedMeanwhile.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    return fixedStamp();
}

bool link(const fs::path &at, const wchar_t *target, DWORD flags = 0) {
    if (CreateSymbolicLinkW(at.c_str(), target, flags | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) return true;
    std::printf("SKIP %s: Windows refused to create a symbolic link (error %lu)\n", tl::test::current,
                GetLastError());
    return false;
}

// home\.claude is a link to dot\deep\claude, where settings.json is a relative link to ..\shared: the
// file is dot\deep\shared\settings.json, not the home\shared that the two paths read as text would give.
void linkInsideALinkedFolder(bool targetExists) {
    TempDir dir;
    const fs::path deep = dir.path / L"dot" / L"deep", claude = deep / L"claude", shared = deep / L"shared",
                   home = dir.path / L"home", real = shared / L"settings.json",
                   file = home / L".claude" / L"settings.json";
    fs::create_directories(claude);
    fs::create_directories(shared);
    fs::create_directories(home);
    if (targetExists) put(real, kOwn);
    if (!link(claude / L"settings.json", L"..\\shared\\settings.json")) return;
    REQUIRE(link(home / L".claude", claude.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY));

    connect(file, claudeTool());
    CHECK(fs::exists(real) && connected(real));
    CHECK(connected(file));
    CHECK(!fs::exists(home / L"shared"));
    CHECK((GetFileAttributesW((claude / L"settings.json").c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0);

    disconnect(file);
    CHECK(!connected(real));
    if (targetExists) CHECK(same(kOwn, get(real)));
    CHECK(!fs::exists(home / L"shared"));
}

// Connect, disconnect and the state of a settings file whose full path has this many characters.
void worksAtPathLength(size_t length) {
    TempDir dir;
    const std::wstring_view last = L"\\settings.json";
    std::wstring folder = dir.path.native();
    while (folder.size() + last.size() < length) {
        size_t part = std::min<size_t>(length - last.size() - folder.size() - 1, 100);
        if (length - last.size() - folder.size() - 1 - part == 1) --part;  // room for another separator and name
        folder += L"\\" + std::wstring(part, L'x');
    }
    const fs::path file = folder + std::wstring(last);
    REQUIRE(file.native().size() == length);
    for (size_t at_ = dir.path.native().size(); at_ != std::wstring::npos;) {
        at_ = folder.find(L'\\', at_ + 1);
        REQUIRE(CreateDirectoryW(anyLength(folder.substr(0, at_)).c_str(), nullptr) ||
                GetLastError() == ERROR_ALREADY_EXISTS);
    }
    put(anyLength(file), kOwn);

    CHECK(refusal([&] { connect(file, claudeTool()); }) == "");
    CHECK(get(anyLength(file)).find("\\tapalight-hook.exe\"") != std::string::npos);
    CHECK(connected(file));
    CHECK(refusal([&] { disconnect(file); }) == "");
    CHECK(same(kOwn, get(anyLength(file))));
    CHECK(!connected(file));
    CHECK(names(anyLength(folder)).size() == 3);  // the file and its two backups

    // Messages name the path as it was given.
    put(anyLength(file), "{ tapalight-hook");
    const std::string message = refusal([&] { disconnect(file); });
    CHECK(message.find(utf8(file.native())) != std::string::npos);
    CHECK(message.find("\\\\?\\") == std::string::npos);
    fs::remove_all(anyLength(dir.path));
}

// A new file in folders that are not there yet, past the limit.
void makesFoldersAtAnyLength() {
    TempDir dir;
    const fs::path file = dir.path / std::wstring(120, L'a') / std::wstring(120, L'b') / L"settings.json";
    CHECK(refusal([&] { connect(file, claudeTool()); }) == "");
    CHECK(connected(file));
    fs::remove_all(anyLength(dir.path));
}

// What 0.1.0 writes into a new file: every event in order, each with one group of our one hook.
std::string wholeFile(std::initializer_list<std::string_view> events, const std::string &members) {
    std::string out = "{\r\n  \"hooks\": {";
    const char *separator = "";
    for (const auto event : events) {
        out += separator;
        separator = ",";
        out += "\r\n    \"" + std::string(event) + "\": [\r\n      {\r\n        \"hooks\": [\r\n          {" +
               members + "\r\n          }\r\n        ]\r\n      }\r\n    ]";
    }
    return out + "\r\n  }\r\n}\r\n";
}

// Stand-ins for the replace, for the file at savedMeanwhile.
bool (*realReplace)(const wchar_t *, const wchar_t *, const wchar_t *);
int replaces;
constexpr std::string_view kTheirs = "{\"someone\":\"else\"}", kNewer = "{\"newer\":true}";

// Saved after the last check, so it is what the replace displaces.
bool saveThenReplace(const wchar_t *target, const wchar_t *replacement, const wchar_t *backup) {
    if (++replaces == 1) put(savedMeanwhile, kTheirs);
    return realReplace(target, replacement, backup);
}

bool saveBothSidesOfTheReplace(const wchar_t *target, const wchar_t *replacement, const wchar_t *backup) {
    if (++replaces > 1) return realReplace(target, replacement, backup);
    put(savedMeanwhile, kTheirs);
    const bool done = realReplace(target, replacement, backup);
    put(savedMeanwhile, kNewer);
    return done;
}

bool saveDuringThePutBackToo(const wchar_t *target, const wchar_t *replacement, const wchar_t *backup) {
    put(savedMeanwhile, ++replaces == 1 ? kTheirs : kNewer);
    return realReplace(target, replacement, backup);
}

bool saveThenFailThePutBack(const wchar_t *target, const wchar_t *replacement, const wchar_t *backup) {
    if (++replaces == 1) {
        put(savedMeanwhile, kTheirs);
        return realReplace(target, replacement, backup);
    }
    SetLastError(ERROR_ACCESS_DENIED);
    return false;
}

// What ERROR_UNABLE_TO_MOVE_REPLACEMENT_2 leaves: the settings file renamed, the replacement where it was.
bool stopHalfway(const wchar_t *target, const wchar_t *, const wchar_t *backup) {
    MoveFileExW(target, backup, 0);
    SetLastError(ERROR_UNABLE_TO_MOVE_REPLACEMENT_2);
    return false;
}

bool stopHalfwayAndTakeTheName(const wchar_t *target, const wchar_t *replacement, const wchar_t *backup) {
    stopHalfway(target, replacement, backup);
    put(savedMeanwhile, kNewer);
    SetLastError(ERROR_UNABLE_TO_MOVE_REPLACEMENT_2);
    return false;
}

// Connects a file holding kOwn with that stand-in, and gives the message of the refusal.
std::string connectWith(decltype(seam::replaceFile) standIn, const fs::path &file) {
    put(file, kOwn);
    savedMeanwhile = file;
    replaces = 0;
    realReplace = seam::replaceFile;
    seam::replaceFile = standIn;
    const std::string message = refusal([&] { connect(file, claudeTool()); });
    seam::replaceFile = realReplace;
    return message;
}

// The one backup whose content that is; its path must be in the message.
bool keptAndNamed(const fs::path &folder, std::string_view content, const std::string &message) {
    for (const auto &backup : backups(folder))
        if (get(backup) == content) return message.find(utf8(backup.native())) != std::string::npos;
    return false;
}

}  // namespace

TEST(a_change_after_the_last_check_is_put_back) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const std::string message = connectWith(saveThenReplace, file);
    CHECK(message.find("changed while being edited") != std::string::npos);
    CHECK(message.find(utf8(file.native())) != std::string::npos);
    CHECK(get(file) == kTheirs);
    CHECK(keptAndNamed(dir.path, kTheirs, message));
    CHECK(names(dir.path).size() == 2);  // the settings file and the copy of their version
}

TEST(a_save_newer_than_the_replace_is_left_in_place) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const std::string message = connectWith(saveBothSidesOfTheReplace, file);
    CHECK(get(file) == kNewer);
    CHECK(keptAndNamed(dir.path, kTheirs, message));
    CHECK(names(dir.path).size() == 2);
}

TEST(a_save_during_the_put_back_is_kept_too) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const std::string message = connectWith(saveDuringThePutBackToo, file);
    CHECK(get(file) == kTheirs);
    CHECK(keptAndNamed(dir.path, kTheirs, message));
    CHECK(keptAndNamed(dir.path, kNewer, message));
    CHECK(names(dir.path).size() == 3);
}

TEST(a_put_back_that_fails_says_where_the_other_version_is) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const std::string message = connectWith(saveThenFailThePutBack, file);
    CHECK(connected(file));  // ours is still there
    CHECK(keptAndNamed(dir.path, kTheirs, message));
    CHECK(names(dir.path).size() == 2);
}

TEST(a_replace_that_stops_halfway_has_the_file_moved_back) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const std::string message = connectWith(stopHalfway, file);
    CHECK(message.find(utf8(file.native())) != std::string::npos);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);
}

TEST(a_halfway_replace_that_cannot_be_undone_says_where_the_file_is) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const std::string message = connectWith(stopHalfwayAndTakeTheName, file);
    CHECK(get(file) == kNewer);
    CHECK(keptAndNamed(dir.path, kOwn, message));
    CHECK(names(dir.path).size() == 2);
}

TEST(a_read_only_settings_file_is_refused_without_a_backup) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    REQUIRE(SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY));
    CHECK(refusal([&] { connect(file, claudeTool()); }).find(utf8(file.native())) != std::string::npos);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
}

TEST(a_replaced_settings_file_keeps_its_attributes) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    REQUIRE(SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_HIDDEN));
    connect(file, claudeTool());
    CHECK((GetFileAttributesW(file.c_str()) & FILE_ATTRIBUTE_HIDDEN) != 0);
    CHECK(connected(file));
}

TEST(Connect_creates_a_missing_file_and_its_folder) {
    TempDir dir;
    const fs::path file = dir.path / L"new" / L"hooks.json";
    connect(file, codexTool());
    CHECK(connected(file));
    const std::string command = "C:\\Apps\\Tapalight\\tapalight-hook.exe codex";
    CHECK(at(file, "hooks/Stop/0/hooks/0/command").text == command);
    CHECK(at(file, "hooks/Stop/0/hooks/0/commandWindows").text == command);
    CHECK(at(file, "hooks/Stop/0/hooks/0/timeout").text == "5");
}

TEST(Claude_uses_the_exec_form_and_every_listed_event) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    connect(file, claudeTool(), L"C:\\Program Files\\T\\tapalight-hook.exe");
    CHECK(at(file, "hooks").members.size() == 16);
    CHECK(at(file, "hooks/PermissionRequest/0/hooks/0/command").text == "C:\\Program Files\\T\\tapalight-hook.exe");
    CHECK(at(file, "hooks/PermissionRequest/0/hooks/0/args/0").text == "claude");
}

TEST(The_codex_command_runs_under_both_shells_and_is_recognised_plain) { runsUnderBothShells(L"plain"); }
TEST(The_codex_command_runs_under_both_shells_and_is_recognised_Jose) { runsUnderBothShells(L"Jos\u00E9"); }
TEST(The_codex_command_runs_under_both_shells_and_is_recognised_John_Smith) { runsUnderBothShells(L"John Smith"); }
TEST(The_codex_command_runs_under_both_shells_and_is_recognised_OBrien) { runsUnderBothShells(L"O'Brien"); }
TEST(The_codex_command_runs_under_both_shells_and_is_recognised_Mary_ONeil) { runsUnderBothShells(L"Mary O'Neil"); }

TEST(A_codex_path_no_shell_can_be_trusted_with_is_refused) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    CHECK_THROWS(connect(file, codexTool(), L"C:\\A & B\\tapalight-hook.exe"), SettingsError);
    for (const wchar_t c : std::wstring_view(L"&<>()@^|%!$`\""))
        CHECK_THROWS(connect(file, codexTool(), std::wstring(L"C:\\a") + c + L"\\tapalight-hook.exe"), SettingsError);
    CHECK(names(dir.path).empty());
}

TEST(Disconnect_ignores_a_file_that_cannot_hold_our_hooks_empty) { ignoredByDisconnect(""); }
TEST(Disconnect_ignores_a_file_that_cannot_hold_our_hooks_comment) { ignoredByDisconnect("{ // nothing of ours\n}"); }

TEST(Emoji_stay_as_written) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, "{\"note\":\"go 🚀\",\"literal\":\"\\\\uD83D\\\\uDE80\"}");
    connect(file, claudeTool());
    const std::string text = get(file);
    CHECK(text.find("go 🚀") != std::string::npos);
    CHECK(text.find("\\\\uD83D\\\\uDE80") != std::string::npos);
}

TEST(Connect_keeps_the_users_hooks_and_disconnect_restores_the_content) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    connect(file, claudeTool());
    CHECK(at(file, "hooks/PreToolUse/0/hooks/0/command").text == "rtk hook");
    CHECK(get(file).find("dark ✓ café") != std::string::npos);
    disconnect(file);
    CHECK(same(kOwn, get(file)));
}

TEST(Connecting_twice_does_not_duplicate) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    connect(file, claudeTool());
    const std::string once = get(file);
    connect(file, claudeTool());
    CHECK(at(file, "hooks/Stop").items.size() == 1);
    CHECK(get(file) == once);
}

TEST(Our_hook_in_a_shared_group_is_removed_alone) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, R"({"hooks":{"Stop":[{"hooks":[{"type":"command","command":"mine"},{"type":"command","command":"C:\\x\\tapalight-hook.exe","args":["claude"]}]}]}})");
    disconnect(file);
    CHECK(same(R"({"hooks":{"Stop":[{"hooks":[{"type":"command","command":"mine"}]}]}})", get(file)));
}

TEST(Anything_unexpected_is_refused_and_left_alone_comment) { refusedAndLeftAlone("{ // tapalight-hook\n}"); }
TEST(Anything_unexpected_is_refused_and_left_alone_duplicate) { refusedAndLeftAlone("{\"a\":\"tapalight-hook\",\"a\":2}"); }
TEST(Anything_unexpected_is_refused_and_left_alone_hooks_array) { refusedAndLeftAlone("{\"x\":\"tapalight-hook\",\"hooks\":[]}"); }
TEST(Anything_unexpected_is_refused_and_left_alone_event_object) { refusedAndLeftAlone("{\"x\":\"tapalight-hook\",\"hooks\":{\"Stop\":{}}}"); }
TEST(Anything_unexpected_is_refused_and_left_alone_root_array) { refusedAndLeftAlone("[\"tapalight-hook\"]"); }
TEST(Anything_unexpected_is_refused_and_left_alone_broken) { refusedAndLeftAlone("{broken tapalight-hook"); }

TEST(Bom_is_accepted_and_line_endings_are_kept) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, "\xEF\xBB\xBF{\r\n  \"theme\": \"x\"\r\n}\r\n");
    connect(file, claudeTool());
    const std::string text = get(file);
    CHECK(text.front() == '{');
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] == '\n') CHECK(i > 0 && text[i - 1] == '\r');
    // A file of bare line feeds keeps them.
    put(file, "{\n  \"theme\": \"x\"\n}\n");
    connect(file, claudeTool());
    CHECK(get(file).find('\r') == std::string::npos);
    CHECK(get(file).ends_with("}\n"));
}

TEST(Every_change_keeps_its_own_backup) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    connect(file, claudeTool());
    disconnect(file);
    const auto found = backups(dir.path);
    REQUIRE(found.size() == 2);
    for (const auto &backup : found)
        CHECK(backup.filename().native().starts_with(L"settings.json.tapalight-"));
    CHECK(get(found[0]) == kOwn || get(found[1]) == kOwn);
}

TEST(Disconnect_without_our_entries_rewrites_nothing) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    disconnect(file);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);
}

TEST(A_linked_settings_file_is_edited_at_its_target) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json", real = dir.path / L"real", target = real / L"settings.json";
    fs::create_directories(real);
    put(target, kOwn);
    if (!CreateSymbolicLinkW(file.c_str(), target.c_str(), SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
        std::printf("SKIP %s: Windows refused to create a symbolic link (error %lu)\n", tl::test::current,
                    GetLastError());
        return;
    }

    connect(file, claudeTool());

    CHECK((GetFileAttributesW(file.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    CHECK(get(target).find("tapalight-hook.exe\"") != std::string::npos);
    CHECK(connected(file));
    CHECK(backups(real).size() == 1);
    CHECK(backups(dir.path).empty());

    // A link to a file that is not there yet: the file is made where the link points.
    REQUIRE(DeleteFileW(target.c_str()));
    connect(file, claudeTool());
    CHECK((GetFileAttributesW(file.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    CHECK(connected(target));

    // A relative link to a link, as between a settings folder and a dotfiles folder.
    const fs::path second = dir.path / L"second.json";
    REQUIRE(CreateSymbolicLinkW(second.c_str(), L"settings.json", SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE));
    disconnect(second);
    CHECK((GetFileAttributesW(second.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    CHECK((GetFileAttributesW(file.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0);
    CHECK(!connected(target));
}

TEST(a_link_inside_a_linked_folder_is_followed_as_Windows_follows_it) { linkInsideALinkedFolder(true); }
TEST(a_dangling_link_inside_a_linked_folder_is_made_where_Windows_would_look) { linkInsideALinkedFolder(false); }

TEST(a_settings_path_of_240_characters_works) { worksAtPathLength(240); }
TEST(a_settings_path_of_300_characters_works) { worksAtPathLength(300); }
TEST(missing_folders_past_the_path_limit_are_made) { makesFoldersAtAnyLength(); }

TEST(a_change_saved_while_the_backup_is_written_is_kept) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    const auto clock = backupStamp;
    savedMeanwhile = file;
    backupStamp = stampAndSave;
    const std::string message = refusal([&] { connect(file, claudeTool()); });
    backupStamp = clock;
    CHECK(message.find("changed while being edited") != std::string::npos);
    CHECK(get(file) == "{\"someone\":\"else\"}");
    CHECK(names(dir.path).size() == 1);  // neither a temporary file nor a backup is left
}

TEST(a_file_locked_while_the_backup_is_written_is_named_as_it_was_given) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    const auto clock = backupStamp;
    savedMeanwhile = file;
    backupStamp = stampAndLock;
    const std::string message = refusal([&] { connect(file, claudeTool()); });
    backupStamp = clock;
    CloseHandle(lockedMeanwhile);
    CHECK(message.find(utf8(file.native())) != std::string::npos);
    CHECK(message.find("\\\\?\\") == std::string::npos);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);
}

TEST(A_change_between_read_and_replace_aborts) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    const std::string message = refusal([&] {
        editSettings(file, [&](Json &root) {
            put(file, "{\"someone\":\"else\"}");  // another program saves while we hold the old content
            root.members.emplace_back("ours", jsonNumber("1"));
            return true;
        });
    });
    CHECK(message.find("changed while being edited") != std::string::npos);
    CHECK(get(file) == "{\"someone\":\"else\"}");
    CHECK(names(dir.path).size() == 1);  // neither a temporary file nor a backup is left
}

TEST(a_file_made_while_a_new_one_is_prepared_is_not_overwritten) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    CHECK_THROWS(editSettings(file, [&](Json &root) {
        put(file, "{\"someone\":\"else\"}");
        root.members.emplace_back("ours", jsonNumber("1"));
        return true;
    }), SettingsError);
    CHECK(get(file) == "{\"someone\":\"else\"}");
    CHECK(names(dir.path).size() == 1);
}

TEST(running_out_of_memory_while_editing_leaves_the_file_unchanged) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    CHECK_THROWS(editSettings(file, [](Json &) -> bool { throw std::bad_alloc(); }), SettingsError);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);
}

TEST(A_backup_never_overwrites_another) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const auto clock = backupStamp;
    backupStamp = fixedStamp;
    const fs::path first = dir.path / L"settings.json.tapalight-20260102-030405006.bak";
    put(first, "earlier");
    put(file, kOwn);
    connect(file, claudeTool());
    const std::string after = get(file);
    disconnect(file);
    backupStamp = clock;

    CHECK(get(first) == "earlier");
    CHECK(get(dir.path / L"settings.json.tapalight-20260102-030405006-1.bak") == kOwn);
    CHECK(get(dir.path / L"settings.json.tapalight-20260102-030405006-2.bak") == after);
    CHECK(backups(dir.path).size() == 3);
}

TEST(backups_are_named_by_the_local_time) {
    const std::string stamp = backupStamp();
    REQUIRE(stamp.size() == 18);
    for (size_t i = 0; i < stamp.size(); ++i) CHECK(i == 8 ? stamp[i] == '-' : stamp[i] >= '0' && stamp[i] <= '9');
}

TEST(A_utf16_file_with_our_entry_is_refused) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    const std::wstring_view text =
        LR"({"hooks":{"Stop":[{"hooks":[{"type":"command","command":"C:\\x\\tapalight-hook.exe"}]}]}})";
    std::string bytes = "\xFF\xFE";
    bytes.append(reinterpret_cast<const char *>(text.data()), text.size() * sizeof(wchar_t));
    put(file, bytes);
    const std::string name = utf8(file.native());
    CHECK(refusal([&] { disconnect(file); }).find(name) != std::string::npos);
    CHECK(refusal([&] { connect(file, claudeTool()); }).find(name) != std::string::npos);
    CHECK(!connected(file));
    CHECK(get(file) == bytes);
    CHECK(names(dir.path).size() == 1);
}

TEST(Golden_codex_commands_plain) { golden(L"plain", "C:\\Apps\\plain\\tapalight-hook.exe codex"); }
TEST(Golden_codex_commands_precomposed) { golden(L"Jos\u00E9", "C:\\Apps\\Jos\u00E9\\tapalight-hook.exe codex"); }
TEST(Golden_codex_commands_combining) { golden(L"Jose\u0301", "C:\\Apps\\Jose\u0301\\tapalight-hook.exe codex"); }
TEST(Golden_codex_commands_chinese) { golden(L"\u4E2D\u6587", "C:\\Apps\\\u4E2D\u6587\\tapalight-hook.exe codex"); }
TEST(Golden_codex_commands_emoji) {
    golden(L"\U0001F600", "cmd /d /c \"C:\\Apps\\\U0001F600\\tapalight-hook.exe\" codex");
}
TEST(Golden_codex_commands_spaced) {
    golden(L"John Smith", "cmd /d /c \"C:\\Apps\\John Smith\\tapalight-hook.exe\" codex");
}
TEST(Golden_codex_commands_apostrophe) {
    golden(L"O'Brien", "cmd /d /c \"C:\\Apps\\O'Brien\\tapalight-hook.exe\" codex");
}

TEST(a_new_claude_file_is_byte_for_byte_that_of_0_1_0) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    connect(file, claudeTool());
    CHECK(get(file) ==
          wholeFile({"SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse",
                     "PostToolUseFailure", "PermissionRequest", "PermissionDenied", "Notification", "Elicitation",
                     "ElicitationResult", "Stop", "StopFailure", "SubagentStart", "SubagentStop", "Interrupt"},
                    "\r\n            \"type\": \"command\","
                    "\r\n            \"command\": \"C:\\\\Apps\\\\Tapalight\\\\tapalight-hook.exe\","
                    "\r\n            \"args\": [\r\n              \"claude\"\r\n            ],"
                    "\r\n            \"timeout\": 5"));
}

TEST(a_new_codex_file_is_byte_for_byte_that_of_0_1_0) {
    TempDir dir;
    const fs::path file = dir.path / L"hooks.json";
    connect(file, codexTool());
    CHECK(get(file) ==
          wholeFile({"SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse",
                     "PermissionRequest", "Stop", "SubagentStart", "SubagentStop", "Interrupt"},
                    "\r\n            \"type\": \"command\","
                    "\r\n            \"command\": \"C:\\\\Apps\\\\Tapalight\\\\tapalight-hook.exe codex\","
                    "\r\n            \"commandWindows\": \"C:\\\\Apps\\\\Tapalight\\\\tapalight-hook.exe codex\","
                    "\r\n            \"timeout\": 5"));
}

TEST(only_entries_that_run_our_program_are_removed) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    // The empty lists and the odd entries were the user's before, so they stay.
    const std::string theirs =
        R"({"type":"command","command":"tapalight-hook.exe.old"},{"command":"\"C:\\a\\tapalight-hook.exe"},)"
        R"({"command":7},{"prompt":"tapalight-hook.exe"},{"command":"mytapalight-hook.exe codex"})";
    const std::string ours =
        R"({"command":"  C:/a/TAPALIGHT-HOOK.EXE  "},{"command":"cmd /d /c \"C:\\a b\\tapalight-hook.exe\" codex"},)"
        R"({"command":"\u00a0\"C:\\a b\\tapalight-hook.exe\""},{"command":"C:tapalight-hook.exe"})";
    put(file, "{\"hooks\":{\"A\":[],\"B\":[{\"hooks\":[]}],\"C\":[{\"hooks\":[" + theirs + "," + ours + "]}]}}");
    disconnect(file);
    CHECK(same("{\"hooks\":{\"A\":[],\"B\":[{\"hooks\":[]}],\"C\":[{\"hooks\":[" + theirs + "]}]}}", get(file)));
}

TEST(a_hook_path_with_a_lone_surrogate_is_refused) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    const std::wstring exe = std::wstring(L"C:\\a") + static_cast<wchar_t>(0xD800) + L"\\tapalight-hook.exe";
    CHECK_THROWS(connect(file, claudeTool(), exe), SettingsError);
    CHECK_THROWS(connect(file, codexTool(), exe), SettingsError);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);
}

TEST(a_locked_settings_file_is_reported_and_unchanged) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    const HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    const std::string name = utf8(file.native());
    CHECK(refusal([&] { connect(file, claudeTool()); }).find(name) != std::string::npos);
    CHECK(refusal([&] { disconnect(file); }).find(name) != std::string::npos);
    const auto state = claudeTool().linkState(file);
    CHECK(state.first == Link::Problem);
    CHECK(state.second.find(name) != std::string::npos);
    CloseHandle(held);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);
}

// Held by a reader that lets others read but not replace: the change cannot be made.
TEST(a_settings_file_that_cannot_be_replaced_leaves_nothing_behind) {
    TempDir dir;
    const fs::path file = dir.path / L"settings.json";
    put(file, kOwn);
    const HANDLE held = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(held != INVALID_HANDLE_VALUE);
    CHECK_THROWS(connect(file, claudeTool()), SettingsError);
    CloseHandle(held);
    CHECK(get(file) == kOwn);
    CHECK(names(dir.path).size() == 1);  // neither a temporary file nor a backup
}

TEST(link_state_reports_a_problem_with_its_message) {
    TempDir dir;
    const fs::path folder = dir.path / L"\u4E2D\u6587", file = folder / L"settings.json";
    fs::create_directories(folder);
    CHECK(claudeTool().linkState(file) == std::pair(Link::NotConnected, std::string()));
    put(file, "{}");
    CHECK(claudeTool().linkState(file) == std::pair(Link::NotConnected, std::string()));
    connect(file, claudeTool());
    CHECK(claudeTool().linkState(file) == std::pair(Link::Connected, std::string()));
    put(file, "{broken");
    const auto state = claudeTool().linkState(file);
    CHECK(state.first == Link::Problem);
    CHECK(state.second.find(utf8(file.native())) != std::string::npos);
    CHECK(state.second.find("\u4E2D\u6587") != std::string::npos);
}

TEST(Config_folder_variables_are_honoured) {
    const Env env = [](const wchar_t *name) -> std::optional<std::wstring> {
        if (std::wstring_view(name) == L"CLAUDE_CONFIG_DIR") return L"D:\\cfg";
        return std::nullopt;
    };
    CHECK(settingsFile(claudeTool(), env, L"C:\\Users\\u").native() == L"D:\\cfg\\settings.json");
    CHECK(settingsFile(codexTool(), env, L"C:\\Users\\u").native() == L"C:\\Users\\u\\.codex\\hooks.json");
    const Env blank = [](const wchar_t *) -> std::optional<std::wstring> { return L" \t"; };
    CHECK(settingsFile(claudeTool(), blank, L"C:\\Users\\u").native() == L"C:\\Users\\u\\.claude\\settings.json");
}

TEST(the_tools_are_those_of_the_hook_list) {
    REQUIRE(allTools().size() == kHookTools.size());
    for (size_t i = 0; i < kHookTools.size(); ++i) {
        CHECK(allTools()[i]->hook->id == kHookTools[i].id);
        CHECK(findTool(kHookTools[i].id) == allTools()[i]);
    }
    CHECK(!findTool("other"));
    CHECK(claudeTool().storageKey == "Claude");
    CHECK(codexTool().storageKey == "Codex");
    CHECK(std::wstring_view(claudeTool().cannotReport).empty());
    CHECK(std::wstring_view(codexTool().cannotReport) == L"Failed");
    CHECK(std::wstring_view(claudeTool().connectedNote) == L"Restart any Claude sessions that are already open.");
    CHECK(std::wstring_view(codexTool().connectedNote) ==
          L"Codex will ask you to review and trust the new hooks. Until you do, it reports nothing.");
}

TEST(translate_marks_codex_forks_only) {
    const auto marked = [](const Tool &tool, std::string name, std::optional<std::string> source) {
        Event e;
        e.tool = tool.hook->id;
        e.name = std::move(name);
        e.session = "s";
        e.source = std::move(source);
        tool.translate(e);
        return e.provisionalHelper;
    };
    CHECK(marked(codexTool(), "SessionStart", "fork"));
    CHECK(!marked(codexTool(), "SessionStart", "startup"));
    CHECK(!marked(codexTool(), "SessionStart", std::nullopt));
    CHECK(!marked(codexTool(), "UserPromptSubmit", "fork"));
    CHECK(!marked(claudeTool(), "SessionStart", "fork"));
}

TEST(a_codex_fork_through_readEvent_stays_idle) {
    const auto after = [](const std::string &app) {
        StatusBoard board;
        for (const std::string &rest : {std::string(R"("hook_event_name":"SessionStart","source":"fork")"),
                                        std::string(R"("hook_event_name":"UserPromptSubmit")")}) {
            const auto event = readEvent("{\"app\":\"" + app + "\",\"session_id\":\"t1\"," + rest + "}");
            REQUIRE(event);
            board.handle(*event, 0);
        }
        return board.display(1);
    };
    CHECK(after("codex") == Status::Idle);
    CHECK(after("claude") == Status::Running);
    CHECK(!readEvent("not a message"));
}

TEST(codex_path_chars_match_dotnet) {
    std::string list = readFile(programFolder().parent_path() / L"tests" / L"native" / L"codex_path_chars.txt").value_or("");
    std::erase(list, '\r');
    std::set<unsigned> listed;
    for (size_t at_ = 0; at_ < list.size();) {
        const size_t end = list.find('\n', at_);
        listed.insert(static_cast<unsigned>(std::stoul(list.substr(at_, end - at_), nullptr, 16)));
        if (end == std::string::npos) break;
        at_ = end + 1;
    }
    CHECK(listed.size() > 50000);

    const std::wstring_view punctuation = L"_-.:\\/~";
    int wrong = 0;
    for (unsigned unit = 0; unit < 0x10000; ++unit) {
        const wchar_t c = static_cast<wchar_t>(unit);
        const std::wstring exe = std::wstring(L"C:\\a") + c + L"\\tapalight-hook.exe";
        bool bare = false;
        try {
            const Json entry = codexTool().entry(exe);
            bare = !entry.members.empty() && entry.members[1].second.text.starts_with("C:\\a");
        } catch (const SettingsError &) {
        }
        if (bare != (listed.contains(unit) || punctuation.find(c) != std::wstring_view::npos)) ++wrong;
    }
    CHECK(wrong == 0);
}
