// Claude Code and Codex run this for each hook event. It forwards a few allow-listed fields to
// Tapalight over loopback, and nothing at all for input that bears the mark of another program that runs their
// hooks. It prints nothing and always exits 0, so it can never block a task.
// C++ because it runs on every tool call: it starts several times faster than a .NET program.
#include <winsock2.h>
#include <windows.h>
#include <string>

#include "hook/message.h"

namespace {

std::string read_all() {
    std::string data;
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    char buffer[65536];
    DWORD n = 0;
    while (ReadFile(in, buffer, sizeof buffer, &n, nullptr) && n > 0) data.append(buffer, n);
    return data;
}

// What the variable holds, or "" if that is not short plain text.
std::string variable(const wchar_t *name) {
    wchar_t value[80];
    const DWORD length = name ? GetEnvironmentVariableW(name, value, 80) : 0;
    if (length >= 80) return {};  // too long, and value was not filled in
    std::string text;
    for (DWORD i = 0; i < length; ++i) {
        if (value[i] > 0x7E) return {};
        text += static_cast<char>(value[i]);
    }
    return text;
}

void send(const std::string &text) {
    int port = 47652;
    wchar_t env[8];
    const DWORD length = GetEnvironmentVariableW(L"TAPALIGHT_PORT", env, 8);
    if (length >= 8) return;  // too long to be a port, and env was not filled in
    if (length > 0) port = _wtoi(env);
    if (port < 1 || port > 65535) return;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s != INVALID_SOCKET) {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(static_cast<u_short>(port));
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sendto(s, text.data(), static_cast<int>(text.size()), 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
        closesocket(s);
    }
    WSACleanup();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    try {
        const tl::HookTool &tool = tl::hook::toolFor(arguments);
        const std::string out = tl::hook::message(read_all(), tool, variable(tool.hostVariable));
        if (!out.empty()) send(out);
    } catch (...) {
        // Reporting a status must never affect the task being watched.
    }
    return 0;
}
