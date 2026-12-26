#include "app/tray.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <set>
#include <utility>

#include "app/labels.h"
#include "app/name_dialog.h"
#include "app/theme.h"
#include "core/chat_slots.h"
#include "core/text.h"
#include "tools/tool.h"

namespace tl {
namespace {

constexpr UINT kId = 1;
constexpr ULONGLONG kLinksClosed = 30000;
constexpr int kDotSize = 32;  // the shell scales it down, so it stays sharp when the display scale changes
enum Command { kPause = 1, kSettings, kQuit, kPauseBriefly, kClearShown, kFirstChat };
enum ChatAction { kWaiting, kAll, kDismiss, kPin, kUnpin, kRemind, kNickname, kLayout, kRemoveLayout };
constexpr COLORREF kGray = RGB(128, 128, 128), kSilver = RGB(192, 192, 192);

COLORREF dotColour(const Snapshot &snapshot, const Looks &looks) {
    if (snapshot.paused) return kGray;
    const auto look = looks.of(snapshot.shown);
    return look ? RGB(look->r, look->g, look->b) : kSilver;
}

// A filled circle with smooth edges, made by sampling each pixel sixteen times.
HBITMAP dotImage(COLORREF colour, int size) {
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
            pixels[y * size + x] = alpha << 24 | (GetRValue(colour) * alpha / 255) << 16 |
                                   (GetGValue(colour) * alpha / 255) << 8 | GetBValue(colour) * alpha / 255;
        }
    }
    return image;
}

HICON dot(COLORREF colour, int size) {
    const HBITMAP image = dotImage(colour, size);
    if (!image) return nullptr;
    const HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO parts{TRUE, 0, 0, mask, image};
    const HICON icon = CreateIconIndirect(&parts);
    DeleteObject(mask);
    DeleteObject(image);
    return icon;
}

// Windows owns the attached submenus, but the bitmaps must live until the root menu is gone.
struct Dashboard {
    struct Choice {
        ChatAction action;
        size_t row;
        ChatSlot slot = ChatSlot::Unassigned;
        std::uint64_t serial = 0;
        Reminder reminder = Reminder::Seen;
    };
    std::vector<Choice> choices;
    HMENU menu = CreatePopupMenu();
    HBITMAP dots[4]{};
    ~Dashboard() {
        if (menu) DestroyMenu(menu);
        for (auto dot : dots)
            if (dot) DeleteObject(dot);
    }

    void counts(const std::vector<SessionInfo> &sessions, const Looks &looks) {
        int i = 0;
        for (const auto &[status, label] : tray_counts(sessions)) {
            if (!AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, (L"  " + label).c_str())) continue;
            if (auto look = looks.of(status)) {
                MENUITEMINFOW item{};
                item.cbSize = sizeof item;
                item.fMask = MIIM_BITMAP;
                item.hbmpItem = dots[i++] = dotImage(RGB(look->r, look->g, look->b), GetSystemMetrics(SM_CYMENUCHECK));
                SetMenuItemInfoW(menu, GetMenuItemCount(menu) - 1, TRUE, &item);
            }
        }
    }

    static HMENU submenu(HMENU parent, const wchar_t *title) {
        const HMENU list = CreatePopupMenu();
        if (!list) return nullptr;
        if (!AppendMenuW(parent, MF_POPUP, reinterpret_cast<UINT_PTR>(list), title)) {
            DestroyMenu(list);
            return nullptr;
        }
        return list;
    }

    void add(HMENU list, const wchar_t *label, Choice choice, UINT flags = 0) {
        if (AppendMenuW(list, MF_STRING | flags, kFirstChat + choices.size(), label)) choices.push_back(choice);
    }

    void chats(const wchar_t *title, ChatAction action, const std::vector<SessionInfo> &sessions,
               const std::vector<PickerRow> &rows) {
        const HMENU list = submenu(menu, title);
        if (!list) return;
        for (size_t i = 0; i < sessions.size(); ++i) {
            if (action == kWaiting && sessions[i].status != Status::Attention) continue;
            if (action == kDismiss && !sessions[i].completion) continue;
            const auto label = tray_chat(rows[i], action == kWaiting || action == kAll);
            add(list, label.c_str(), {action, i});
        }
        if (!GetMenuItemCount(list))
            EnableMenuItem(menu, GetMenuItemCount(menu) - 1, MF_BYPOSITION | MF_GRAYED);
        else if (action == kDismiss && GetMenuItemCount(list) > 1) {
            AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(list, MF_STRING, kClearShown, L"Clear all shown results");
        }
    }

    void layoutsMenu(const std::vector<std::wstring> &names, const Config &config) {
        const HMENU list = submenu(menu, L"Switch layout");
        if (!list) return;
        const auto current = currentLayout(config);
        const size_t builtins = layouts().size();
        for (size_t i = 0; i < names.size(); ++i) {
            if (i == builtins) AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
            const auto label = menu_text(utf8(names[i]));
            add(list, label.c_str(), {kLayout, i}, names[i] == current ? MF_CHECKED : 0);
        }
        if (names.size() == builtins) return;
        AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
        if (const HMENU remove = submenu(list, L"Remove saved layout"))
            for (size_t i = builtins; i < names.size(); ++i)
                add(remove, menu_text(utf8(names[i])).c_str(), {kRemoveLayout, i});
    }

    void pins(ChatSlot slot, const PickerView &view, const std::vector<PickerRow> &rows) {
        std::wstring title = slot == ChatSlot::A ? L"Pin chat A" : L"Pin chat B";
        if (std::ranges::any_of(view.rows, &SessionInfo::hasKeyLight))
            title += slot == ChatSlot::A ? L" (left key)" : L" (middle key)";
        const HMENU list = submenu(menu, title.c_str());
        if (!list) return;
        std::optional<size_t> pinned;
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto &s = view.rows[i];
            const bool selected = s.slot == slot && s.pinned;
            if (selected) pinned = i;
            add(list, tray_chat(rows[i], false).c_str(), {kPin, i, slot}, selected ? MF_CHECKED : 0);
        }
        AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
        if (pinned) add(list, L"Use automatic assignment", {kUnpin, *pinned, slot});
        else AppendMenuW(list, MF_STRING | MF_GRAYED | MF_CHECKED, 0, L"Use automatic assignment");
    }

    void reminders(const PickerView &view, const std::vector<PickerRow> &rows) {
        const HMENU list = submenu(menu, L"Request reminders");
        if (!list) return;
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto &s = view.rows[i];
            const auto offer = [&](const Request &r, bool muted) {
                const HMENU choicesForRequest = submenu(list, tray_request(rows[i], r, view.now).c_str());
                if (!choicesForRequest) return;
                const auto option = [&](const wchar_t *label, Reminder reminder) {
                    add(choicesForRequest, label, {kRemind, i, ChatSlot::Unassigned, r.serial, reminder});
                };
                option(L"I've seen this", Reminder::Seen);
                option(L"Remind me in 5 minutes", Reminder::FiveMinutes);
                option(L"Remind me in 15 minutes", Reminder::FifteenMinutes);
                if (muted) option(L"Restore reminder", Reminder::Restore);
            };
            for (const auto &r : s.requests) offer(r, false);
            for (const auto &r : s.muted) offer(r, true);
        }
        if (!GetMenuItemCount(list)) EnableMenuItem(menu, GetMenuItemCount(menu) - 1, MF_BYPOSITION | MF_GRAYED);
    }
};

template <size_t N>
void put(wchar_t (&to)[N], const std::wstring &text) {
    std::wcsncpy(to, text.c_str(), N - 1);
    to[N - 1] = 0;
}

}  // namespace

Tray::Tray(HINSTANCE instance, HWND owner, Engine &engine, Hands &hands, Connections &connections, PickerLabels &labels,
           PickerWindow &picker, const std::filesystem::path &folder, std::function<bool(const std::string &)> open,
           std::function<bool()> stop, std::function<void()> quit)
    : owner_(owner),
      taskbarCreated_(RegisterWindowMessageW(L"TaskbarCreated")),
      model_(engine, hands, connections, folder, std::move(open)),
      window_(instance, model_, [this] { refresh(); }),
      labels_(labels),
      picker_(picker),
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

void Tray::switchLayout(const std::wstring &name) {
    if (!useLayout(model_.config, name)) return;
    model_.hands.releaseAll();
    model_.configChanged();
    window_.layoutChanged();
    picker_.flashLayout(name);
    if (!model_.actionProblem.empty()) say(shown_text(model_.actionProblem));
}

void Tray::refresh() {
    if (closed_) return;
    if (const auto layout = model_.engine.takeLayout()) switchLayout(*layout);
    if (!added_) add();
    const Snapshot snapshot = model_.engine.snapshot();
    window_.refresh(snapshot);
    if (!window_.handle()) model_.readLinks(kLinksClosed);
    // Once, and only when there is an icon to say it from.
    if (snapshot.keysNews && added_ && !std::exchange(toldNews_, true)) say(shown_text(*snapshot.keysNews), true);
    if (added_ && !snapshot.paused)
        if (const auto waiting = model_.engine.takeAlerts(); !waiting.empty())
            say(alert_text(waiting), true, model_.config.alertSound);
    const COLORREF colour = dotColour(snapshot, model_.config.looks);
    const auto problem = model_.problem(snapshot);
    const std::wstring tip = !problem && snapshot.voice != Voice::Off
                                 ? L"Tapalight: " + voice_text(snapshot.voice)
                                 : tray_tooltip_text(snapshot.shown, snapshot.paused, problem);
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
    Dashboard dashboard;
    const HMENU menu = dashboard.menu;
    if (!menu) return;
    const double now = GetTickCount64() / 1000.0;
    if (problem) AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, menu_text(*problem).c_str());
    if (snapshot.voice != Voice::Off)
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, voice_text(snapshot.voice).c_str());
    if (snapshot.sessions.empty() || snapshot.paused)
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, status_text(snapshot.shown, snapshot.paused).c_str());
    dashboard.counts(snapshot.sessions, model_.config.looks);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    // Freeze the menu's order, including the picker letters, while Windows runs its own message loop.
    Picker picker;
    picker.open(snapshot.sessions, now);
    const auto view = picker.view(now);
    const auto rows = labels_.rows(view);
    dashboard.chats(L"Review waiting chats", kWaiting, view.rows, rows);
    dashboard.chats(L"All sessions", kAll, view.rows, rows);
    dashboard.reminders(view, rows);
    dashboard.chats(L"Chat nicknames", kNickname, view.rows, rows);
    for (ChatSlot slot : {ChatSlot::A, ChatSlot::B})
        if (!rows.empty() && usesSlot(snapshot.keys, slot)) dashboard.pins(slot, view, rows);
    dashboard.chats(L"Clear finished sessions", kDismiss, view.rows, rows);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    const auto names = layoutNames(model_.config);
    dashboard.layoutsMenu(names, model_.config);
    if (snapshot.paused) {
        std::wstring resume = L"Resume";
        if (snapshot.resumeAt) {
            const int left = std::max(1, static_cast<int>(std::ceil((*snapshot.resumeAt - now) / 60)));
            resume += L" (" + std::to_wstring(left) + L" min left)";
        }
        AppendMenuW(menu, MF_STRING, kPause, resume.c_str());
    } else {
        AppendMenuW(menu, MF_STRING, kPauseBriefly, L"Pause for 15 minutes");
        AppendMenuW(menu, MF_STRING, kPause, L"Pause until resumed");
    }
    AppendMenuW(menu, MF_STRING, kSettings, L"Settings\u2026");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kQuit, L"Quit");
    SetMenuDefaultItem(menu, kSettings, FALSE);
    SetForegroundWindow(owner_);  // or the menu does not close when the user clicks elsewhere
    const int chosen =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, x, y, 0, owner_, nullptr);
    PostMessageW(owner_, WM_NULL, 0, 0);
    if (closed_) return;  // quit from outside while the menu was up
    if (chosen >= kFirstChat) {
        const size_t index = chosen - kFirstChat;
        if (index >= dashboard.choices.size()) return;
        const auto &choice = dashboard.choices[index];
        if (choice.action == kLayout) return switchLayout(names.at(choice.row));
        if (choice.action == kRemoveLayout) {
            const auto &name = names.at(choice.row);
            const auto prompt = L"Remove the saved layout \"" + name + L"\"? The current keys will keep working.";
            if (MessageBoxW(owner_, prompt.c_str(), L"Remove layout", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) ==
                IDYES && !closed_) {
                model_.config.savedLayouts.erase(name);
                if (model_.config.selectedLayout == name) model_.config.selectedLayout.clear();
                model_.configChanged();
                window_.layoutChanged();
                if (!model_.actionProblem.empty()) say(shown_text(model_.actionProblem));
            }
            return;
        }
        const auto &session = view.rows[choice.row];
        switch (choice.action) {
            case kNickname: {
                const auto name = askName(GetModuleHandleW(nullptr), owner_, session.nickname);
                if (name && !closed_) model_.engine.nickname(session, *name);
                break;
            }
            case kDismiss: model_.engine.dismissFinished({session.completion}); break;
            case kPin:
            case kUnpin: model_.engine.pin(choice.slot, session, choice.action == kPin); break;
            case kRemind: model_.engine.remind(choice.serial, choice.reminder); break;
            case kWaiting:
            case kAll: model_.hands.visit(session, choice.action == kWaiting); break;
            case kLayout:
            case kRemoveLayout: break;  // handled before looking up a session
        }
    } else if (chosen == kClearShown) {
        std::set<std::uint64_t> results;
        for (const auto &session : view.rows)
            if (session.completion) results.insert(session.completion);
        model_.engine.dismissFinished(std::move(results));
    } else if (chosen == kPauseBriefly) {
        model_.engine.pauseFor(15 * 60);
    } else if (chosen == kPause) {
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
