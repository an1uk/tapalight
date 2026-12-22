#include "app/control.h"

#include <windows.h>
#include <aclapi.h>

#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

namespace tl {
namespace {

// The token information that holds this user's SID; empty if Windows will not say.
std::vector<BYTE> userSid() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> info(size);
    if (!size || !GetTokenInformation(token, TokenUser, info.data(), size, &size)) info.clear();
    CloseHandle(token);
    return info;
}

PSID sidIn(std::vector<BYTE> &info) { return reinterpret_cast<TOKEN_USER *>(info.data())->User.Sid; }

// One line of at most 200 bytes, without its end. Nothing if it does not come in time, however the bytes
// are spread out.
std::optional<std::string> readLine(HANDLE pipe, DWORD timeout) {
    std::string line;
    const ULONGLONG end = GetTickCount64() + timeout;
    for (int bytes = 0; bytes < 200 && GetTickCount64() < end;) {
        DWORD waiting = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &waiting, nullptr)) return std::nullopt;
        if (!waiting) {
            Sleep(10);
            continue;
        }
        char c = 0;
        DWORD got = 0;
        if (!ReadFile(pipe, &c, 1, &got, nullptr) || got != 1) return std::nullopt;
        ++bytes;
        if (c == '\n') return line;
        if (c != '\r') line += c;
    }
    return std::nullopt;
}

bool writeLine(HANDLE pipe, std::string line) {
    line += "\r\n";
    DWORD written = 0;
    return WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &written, nullptr) && written == line.size();
}

// Gives the asker a moment to read its answer and hang up. Not FlushFileBuffers, which waits for ever for
// one that never reads.
void awaitReader(HANDLE pipe) {
    const ULONGLONG end = GetTickCount64() + 2000;
    while (GetTickCount64() < end && PeekNamedPipe(pipe, nullptr, 0, nullptr, nullptr, nullptr)) Sleep(10);
}

// A pipe that only this user can open. INVALID_HANDLE_VALUE if it cannot be made as that.
HANDLE makePipe(const std::wstring &name) {
    std::vector<BYTE> user = userSid();
    if (user.empty()) return INVALID_HANDLE_VALUE;
    const DWORD size = sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + GetLengthSid(sidIn(user));
    std::vector<DWORD> memory(size / sizeof(DWORD) + 1);
    ACL *acl = reinterpret_cast<ACL *>(memory.data());
    SECURITY_DESCRIPTOR descriptor;
    if (!InitializeAcl(acl, size, ACL_REVISION) || !AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, sidIn(user)) ||
        !InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE) ||
        !SetSecurityDescriptorOwner(&descriptor, sidIn(user), FALSE))
        return INVALID_HANDLE_VALUE;
    SECURITY_ATTRIBUTES attributes{sizeof attributes, &descriptor, FALSE};
    return CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                            PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 256, 256, 0, &attributes);
}

// Whether the pipe was made by this user, and not by another one posing as Tapalight.
bool ownedByUs(HANDLE pipe) {
    std::vector<BYTE> user = userSid();
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (user.empty() || GetSecurityInfo(pipe, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr,
                                        nullptr, &descriptor) != ERROR_SUCCESS)
        return false;
    const bool ours = owner && EqualSid(owner, sidIn(user));
    LocalFree(descriptor);
    return ours;
}

}  // namespace

std::wstring instanceSuffix(const std::filesystem::path &testData) {
    if (testData.empty()) return {};
    std::wstring folder(32768, L'\0');
    const DWORD length = GetFullPathNameW(testData.c_str(), static_cast<DWORD>(folder.size()), folder.data(), nullptr);
    if (length > 0 && length < folder.size())
        folder.resize(length);
    else
        folder = testData.native();
    while (folder.ends_with(L'\\')) folder.pop_back();
    CharLowerBuffW(folder.data(), static_cast<DWORD>(folder.size()));
    uint64_t hash = 14695981039346656037ULL;  // FNV-1a
    for (wchar_t c : folder) hash = (hash ^ c) * 1099511628211ULL;
    char text[20];
    std::snprintf(text, sizeof text, "-%016llx", static_cast<unsigned long long>(hash));
    return std::wstring(text, text + 17);
}

std::wstring mutexName(const std::wstring &suffix) { return L"Local\\Tapalight" + suffix; }

std::wstring pipeName(const std::wstring &suffix) {
    wchar_t user[257];
    DWORD size = 257;
    if (!GetUserNameW(user, &size)) user[0] = L'\0';
    return std::wstring(L"\\\\.\\pipe\\Tapalight-") + user + suffix;
}

void serveControl(std::wstring pipe, std::function<std::string(const std::string &)> handle,
                  std::function<void(const std::string &)> replied) {
    std::thread([pipe = std::move(pipe), handle = std::move(handle), replied = std::move(replied)] {
        for (;;) {
            const HANDLE server = makePipe(pipe);
            if (server == INVALID_HANDLE_VALUE) {
                Sleep(200);
                continue;
            }
            if (ConnectNamedPipe(server, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
                if (const auto command = readLine(server, 5000)) {
                    if (writeLine(server, handle(*command))) awaitReader(server);
                    replied(*command);
                }
                DisconnectNamedPipe(server);
            }
            CloseHandle(server);
        }
    }).detach();
}

std::optional<std::string> sendControl(const std::wstring &pipe, const std::string &command, unsigned timeout) {
    const auto open = [&] {
        // The server may learn who we are, but not act as us.
        return CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    };
    HANDLE client = open();
    if (client == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(pipe.c_str(), 1000))
        client = open();
    if (client == INVALID_HANDLE_VALUE) return std::nullopt;
    std::optional<std::string> answer;
    if (ownedByUs(client) && writeLine(client, command)) answer = readLine(client, timeout);
    CloseHandle(client);
    return answer;
}

}  // namespace tl
