#include "app/tray.h"

#include <windowsx.h>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <utility>

#include "app/labels.h"
#include "app/theme.h"
#include "tools/tool.h"

namespace tl {
namespace {

constexpr UINT kId = 1;
constexpr ULONGLONG kLinksClosed = 30000;
constexpr int kDotSize = 32;  // the shell scales it down, so it stays sharp when the display scale changes
enum Command { kPause = 1, kSettings, kQuit };
constexpr COLORREF kGray = RGB(128, 128, 128), kSilver = RGB(192, 192, 192);

COLORREF dotColour(const Snapshot &snapshot, const Looks &looks) {
    if (snapshot.paused) return kGray;
    const auto look = looks.of(snapshot.shown);
    return look ? RGB(look->r, look->g, look->b) : kSilver;
}

// A filled circle with smooth edges, made by sampling each pixel sixteen times.
HICON dot(COLORREF colour, int size) {
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void *bits = nullptr;
    const HBITMAP image = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!image) return nullptr;
    auto *pixels = static_cast<uint32_t *>(bits);
    const double centre = size / 2.0, radius = size * 13.0 / 32.0;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int inside = 0;
            for (int s = 0; s < 16; s++) {
                const double dx = x + (s % 4 + 0.5) / 4 - centre, dy = y + (s / 4 + 0.5) / 4 - centre;
                if (dx * dx + dy * dy <= radius * radius) inside++;
            }
            const uint32_t alpha = static_cast<uint32_t>(inside * 255 / 16);
            pixels[y * size + x] = alpha << 24 | static_cast<uint32_t>(GetRValue(colour)) << 16 |
                                   static_cast<uint32_t>(GetGValue(colour)) << 8 | GetBValue(colour);
        }
    }
    const HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO parts{TRUE, 0, 0, mask, image};
    const HICON icon = CreateIconIndirect(&parts);
    DeleteObject(mask);
    DeleteObject(image);
    return icon;
}

template <size_t N>
void put(wchar_t (&to)[N], const std::wstring &text) {
    std::wcsncpy(to, text.c_str(), N - 1);
    to[N - 1] = 0;
}

}  // namespace

Tray::Tray(HINSTANCE instance, HWND owner, Engine &engine, Hands &hands, Connections &connections,
           const std::filesystem::path &folder, std::function<bool(const std::string &)> open,
           std::function<bool()> stop, std::function<void()> quit)
    : owner_(owner),
      taskbarCreated_(RegisterWindowMessageW(L"TaskbarCreated")),
      model_(engine, hands, connections, folder, std::move(open)),
      window_(instance, model_, [this] { refresh(); }),
      stop_(std::move(stop)),
      quit_(std::move(quit)) {
    model_.readLinks();
    colour_ = kSilver;
    icon_ = dot(colour_, kDotSize);
    tip_ = tray_tooltip_text(Status::Idle, false, model_.problem({}));
    balloon_ = !std::ranges::any_of(model_.links, [](const auto &l) { return l.first == Link::Connected; });
    add();
}

NOTIFYICONDATAW Tray::data() const {
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof icon;
    icon.hWnd = owner_;
    icon.uID = kId;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon.uCallbackMessage = kIcon;
    icon.hIcon = icon_;
    put(icon.szTip, tip_);
    return icon;
}

// Fails while there is no taskbar, which then says TaskbarCreated when it comes; refresh() tries too.
void Tray::add() {
    NOTIFYICONDATAW icon = data();
    added_ = Shell_NotifyIconW(NIM_ADD, &icon) || Shell_NotifyIconW(NIM_MODIFY, &icon);
    if (!added_) return;
    icon.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &icon);
    if (!balloon_) return;
    NOTIFYICONDATAW info = data();
    info.uFlags = NIF_INFO | NIF_SHOWTIP;
    info.dwInfoFlags = NIIF_INFO;
    put(info.szInfoTitle, L"Tapalight");
    put(info.szInfo, L"Double-click this icon to connect your AI tools.");
    balloon_ = !Shell_NotifyIconW(NIM_MODIFY, &info);
}

void Tray::modify() {
    NOTIFYICONDATAW icon = data();
    if (!Shell_NotifyIconW(NIM_MODIFY, &icon)) add();
}

void Tray::say(const std::wstring &text, bool later, bool sound) {
    if (closed_ || !added_) return;
    NOTIFYICONDATAW info = data();
    // Now or never, as later it would puzzle, unless it may wait.
    info.uFlags = NIF_INFO | NIF_SHOWTIP | (later ? 0 : NIF_REALTIME);
    info.dwInfoFlags = NIIF_INFO | (sound ? 0 : NIIF_NOSOUND) | NIIF_RESPECT_QUIET_TIME;
    put(info.szInfoTitle, L"Tapalight");
    put(info.szInfo, text);
    Shell_NotifyIconW(NIM_MODIFY, &info);
}

void Tray::refresh() {
    if (closed_) return;
    if (!added_) add();
    const Snapshot snapshot = model_.engine.snapshot();
    window_.refresh(snapshot);
    if (!window_.handle()) model_.readLinks(kLinksClosed);
    // Once, and only when there is an icon to say it from.
    if (snapshot.keysNews && added_ && !std::exchange(toldNews_, true)) say(shown_text(*snapshot.keysNews), true);
    if (added_)
        if (const auto waiting = model_.engine.takeAlerts(); !waiting.empty())
            say(alert_text(waiting), true, model_.config.alertSound);
    const COLORREF colour = dotColour(snapshot, model_.config.looks);
    const std::wstring tip = tray_tooltip_text(snapshot.shown, snapshot.paused, model_.problem(snapshot));
    if (colour == colour_ && tip == tip_) return;
    tip_ = tip;
    if (colour != colour_) {
        colour_ = colour;
        const HICON old = icon_;
        icon_ = dot(colour, kDotSize);
        modify();
        if (old) DestroyIcon(old);
    } else {
        modify();
    }
}

void Tray::menu(int x, int y) {
    const Snapshot snapshot = model_.engine.snapshot();
    const auto problem = model_.problem(snapshot);
    refreshTheme();
    const HMENU menu = CreatePopupMenu();
    if (!menu) return;
    const std::wstring status = problem ? menu_text(*problem) : status_text(snapshot.shown, snapshot.paused);
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, status.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (snapshot.paused ? MF_CHECKED : 0), kPause, L"Pause");
    AppendMenuW(menu, MF_STRING, kSettings, L"Settings\u2026");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kQuit, L"Quit");
    SetMenuDefaultItem(menu, kSettings, FALSE);
    SetForegroundWindow(owner_);  // or the menu does not close when the user clicks elsewhere
    const int chosen =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, x, y, 0, owner_, nullptr);
    PostMessageW(owner_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (closed_) return;  // quit from outside while the menu was up
    if (chosen == kPause) {
        model_.engine.setPaused(!snapshot.paused);
    } else if (chosen == kSettings) {
        window_.open();
    } else if (chosen == kQuit) {
        close();
        if (!stop_())
            MessageBoxW(nullptr, L"The keypad could not be restored. Unplug it and plug it in again.", L"Tapalight",
                        MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        quit_();
    }
}

bool Tray::message(UINT message, WPARAM wParam, LPARAM lParam) {
    try {
        if (message == kChanged) {
            refresh();
        } else if (message == kIcon) {
            if (closed_) return true;
            switch (LOWORD(lParam)) {
                case WM_LBUTTONDBLCLK:
                case NIN_KEYSELECT:
                    window_.open();
                    break;
                case WM_CONTEXTMENU:
                    menu(GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam));
                    break;
            }
        } else if (message == taskbarCreated_ && taskbarCreated_) {
            if (!closed_) add();
        } else {
            return false;
        }
    } catch (const std::exception &) {
        // out of memory: the app must stay up, or a status colour is left on the keypad
    }
    return true;
}

void Tray::close() {
    if (closed_) return;
    closed_ = true;
    window_.close();
    NOTIFYICONDATAW icon = data();
    Shell_NotifyIconW(NIM_DELETE, &icon);
    if (icon_) DestroyIcon(icon_);
    icon_ = nullptr;
}

}  // namespace tl
