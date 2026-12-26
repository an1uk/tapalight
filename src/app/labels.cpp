#include "app/labels.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numeric>
#include <set>
#include <stdexcept>

#include "core/text.h"
#include "tools/tool.h"

namespace tl {

std::wstring shown_text(std::string_view text) {
    try {
        return wide(text);
    } catch (const std::invalid_argument &) {
        // Only what Windows or the library said can be anything else; its plain letters still read.
        std::wstring plain;
        for (const char c : text) plain += static_cast<wchar_t>(static_cast<unsigned char>(c));
        return plain;
    }
}

std::wstring status_text(Status status, bool paused) {
    if (paused) return L"Paused";
    switch (status) {
        case Status::Running: return L"Working";
        case Status::Attention: return L"Needs you";
        case Status::Done: return L"Finished";
        case Status::Failed: return L"Failed";
        case Status::Idle: break;
    }
    return L"Idle";
}

std::vector<size_t> listed_order(const std::vector<std::pair<bool, std::wstring>> &connectedAndName) {
    std::vector<size_t> order(connectedAndName.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::ranges::stable_sort(order, [&](size_t a, size_t b) {
        const auto &[first, name] = connectedAndName[a];
        const auto &[second, other] = connectedAndName[b];
        if (first != second) return first;
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, name.c_str(), -1, other.c_str(), -1, nullptr,
                               nullptr, 0) == CSTR_LESS_THAN;
    });
    return order;
}

std::wstring tool_row_text(Link link, std::string_view problem, std::optional<double> secondsSinceHeard,
                           const wchar_t *waitingIn) {
    if (link == Link::Problem) return L"Problem: " + shown_text(problem);
    if (link == Link::NotConnected) return L"Not connected";
    if (!secondsSinceHeard && waitingIn) return std::wstring(L"Waiting for you to trust it in ") + waitingIn;
    if (!secondsSinceHeard) return L"Connected, nothing heard yet";
    return L"Connected, last event " + std::to_wstring(std::llround(std::floor(*secondsSinceHeard))) + L" s ago";
}

std::wstring keypad_line_text(std::optional<Keypad> keypad, bool restoreOwed) {
    std::wstring found = L"checking\u2026";
    if (keypad) {
        switch (*keypad) {
            case Keypad::Connected: found = L"connected"; break;
            case Keypad::NotFound: found = L"not found"; break;
            case Keypad::MoreThanOne: found = L"more than one"; break;
            case Keypad::Untested: found = L"untested firmware"; break;
            case Keypad::Error: found = L"not answering"; break;
        }
    }
    if (restoreOwed) {
        const bool there = !keypad || keypad == Keypad::Connected;
        found = there ? L"restore owed" : found + L", restore owed";
    }
    return L"Keypad: " + found;
}

std::wstring tray_tooltip_text(Status status, bool paused, const std::optional<std::string> &problem) {
    constexpr size_t kMost = 127;
    std::wstring text = L"Tapalight: " + (problem ? shown_text(*problem) : status_text(status, paused));
    if (text.size() > kMost) {
        const bool splits = text[kMost - 1] >= 0xD800 && text[kMost - 1] <= 0xDBFF;
        text.resize(splits ? kMost - 1 : kMost);
    }
    return text;
}

std::wstring voice_text(Voice voice) {
    switch (voice) {
        case Voice::Ready: return L"Ready for dictation";
        case Voice::Active: return L"Dictation shortcut active";
        case Voice::Return: return L"Return to the dictation app to finish";
        case Voice::Off: return {};
    }
    return {};
}

std::vector<std::pair<Status, std::wstring>> tray_counts(const std::vector<SessionInfo> &sessions) {
    std::vector<std::pair<Status, std::wstring>> lines;
    for (Status status : {Status::Attention, Status::Running, Status::Done, Status::Failed}) {
        const auto n = std::ranges::count(sessions, status, &SessionInfo::status);
        if (!n) continue;
        if (status == Status::Running) {
            const auto quiet = std::ranges::count_if(sessions, [](const auto &session) {
                return session.status == Status::Running && !session.muted.empty();
            });
            std::wstring line;
            if (quiet < n) line = std::to_wstring(n - quiet) + L" working";
            if (quiet) line += (line.empty() ? L"" : L", ") + std::to_wstring(quiet) + L" waiting quietly";
            lines.emplace_back(status, std::move(line));
            continue;
        }
        const auto what = status == Status::Attention ? (n == 1 ? L" chat needs you" : L" chats need you")
                          : status == Status::Done    ? L" finished" : L" failed";
        lines.emplace_back(status, std::to_wstring(n) + what);
    }
    return lines;
}

std::wstring window_problem_text(const std::string &action, const std::vector<std::string> &problems,
                                 const std::vector<std::pair<std::wstring, std::string>> &tools) {
    const auto ofATool = [&](const std::string &message) {
        return std::ranges::any_of(tools, [&](const auto &tool) { return tool.second == message; });
    };
    std::wstring all;
    const auto add = [&all](const std::wstring &line) {
        if (!all.empty()) all += L"\r\n\r\n";
        all += line;
    };
    if (!action.empty() && !ofATool(action)) add(shown_text(action));
    for (auto problem = problems.begin(); problem != problems.end(); ++problem)
        if (*problem != action && !ofATool(*problem) && std::find(problems.begin(), problem, *problem) == problem)
            add(shown_text(*problem));
    for (const auto &[name, message] : tools) add(name + L": " + shown_text(message));
    return all;
}

static std::wstring menu_line(std::wstring text, size_t limit, size_t keep) {
    if (text.size() > limit) {
        // The start says which file and the end what is wrong with it, so the middle goes.
        size_t head = keep, tail = text.size() - (limit - keep - 1);
        if (text[head - 1] >= 0xD800 && text[head - 1] <= 0xDBFF) head--;
        if (text[tail] >= 0xDC00 && text[tail] <= 0xDFFF) tail++;
        text = text.substr(0, head) + L'\u2026' + text.substr(tail);
    }
    for (size_t at = text.find(L'&'); at != std::wstring::npos; at = text.find(L'&', at + 2)) text.insert(at, 1, L'&');
    return text;
}

std::wstring menu_text(std::string_view problem) { return menu_line(shown_text(problem), 80, 30); }

std::wstring tray_chat(const PickerRow &row, bool showDestination) {
    return menu_line(row.tool, 24, 16) + L"  " + menu_line(row.folder, 30, 18) + L"\t" + row.state +
           (showDestination ? L"  \u00b7  " + row.destination : L"");
}

// Match the hook's name grammar even for datagrams from another program. Never display arguments or paths.
static std::wstring operation(const Request &request) {
    const auto &name = request.toolName;
    if (name.empty() || name.size() > 80 || !std::ranges::all_of(name, [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   c == '_' || c == '.' || c == '-' || c == ':';
        })) return {};
    return menu_line(shown_text(name), 26, 12);
}

static std::wstring requestLabel(const Request &request, double now) {
    const auto op = operation(request);
    std::wstring label = request.question ? L"Question" : op.empty() ? L"Permission" : op + L" permission";
    label += L" #" + std::to_wstring(request.serial);
    const auto age = static_cast<long long>(std::max(0.0, now - request.requested));
    label += L"  \u00b7  " + (age < 60 ? std::to_wstring(age) + L" sec" :
                             age < 3600 ? std::to_wstring(age / 60) + L" min" : std::to_wstring(age / 3600) + L" h");
    if (std::isinf(request.shownFrom)) label += L"  (seen)";
    else if (request.shownFrom > now)
        label += L"  (snoozed for " + std::to_wstring(static_cast<int>(std::ceil((request.shownFrom - now) / 60))) +
                 L" min)";
    return label;
}

std::wstring tray_request(const PickerRow &row, const Request &request, double now) {
    return menu_line(row.tool, 24, 16) + L"  " + menu_line(row.folder, 30, 18) + L"  " + requestLabel(request, now);
}

PickerRow option_row(const PickerOption &option, double now) {
    const bool first = option.slot == ChatSlot::A;
    std::wstring action, detail;
    switch (option.command) {
        case PickerCommand::Layout: action = option.layout; break;
        case PickerCommand::Open: action = L"Open chat"; break;
        case PickerCommand::Pin: action = first ? L"Pin to chat A" : L"Pin to chat B"; break;
        case PickerCommand::Unpin: action = first ? L"Unpin chat A" : L"Unpin chat B"; break;
        case PickerCommand::Clear: action = L"Clear finished result"; break;
        case PickerCommand::Back: action = L"Back to chats"; break;
        case PickerCommand::Remind:
            detail = requestLabel(option.request, now);
            switch (option.reminder) {
                case Reminder::Seen: action = L"I've seen this"; break;
                case Reminder::FiveMinutes: action = L"Remind me in 5 minutes"; break;
                case Reminder::FifteenMinutes: action = L"Remind me in 15 minutes"; break;
                case Reminder::Restore: action = L"Restore reminder"; break;
            }
            break;
    }
    return {std::move(action), {}, std::move(detail)};
}

std::wstring app_name(const Tool &tool) {
    const std::wstring name = tool.app->name;
    const bool shared = std::ranges::any_of(
        allTools(), [&](const Tool *other) { return other != &tool && other->app && other->app->name == name; });
    return shared ? name + L" (" + tool.name + L")" : name;
}

std::wstring action_text(const Action &action) {
    return *action.group ? std::wstring(action.group) + L": " + action.name : action.name;
}

std::wstring chosen_text(const Action &action, const Binding &binding) {
    const Tool *tool = action.detail == Detail::Tool ? findTool(binding.value) : nullptr;
    return action_text(action) + (tool && tool->app ? L": " + app_name(*tool) : L"");
}

std::wstring cap_text(const Action &action, const Binding &binding) {
    // The shortcut itself says more than that it is one.
    if (action.detail == Detail::Shortcut && !binding.value.empty()) return shown_text(binding.value);
    return *action.caption ? action.caption : action.name;
}

std::wstring cap_name(std::wstring_view control, const Action &action, const Binding &binding) {
    std::wstring name = std::wstring(control) + L": " + action.name;
    if (const Tool *tool = action.detail == Detail::Tool ? findTool(binding.value) : nullptr; tool && tool->app)
        name += L": " + app_name(*tool);
    else if (action.detail == Detail::Shortcut && !binding.value.empty())
        name += L": " + shown_text(binding.value);
    return name;
}

namespace {

// Any program on this PC can say that it is a tool. Nothing for a name that no tool would have.
std::wstring known_name(const std::string &id) {
    if (const Tool *tool = findTool(id)) return tool->name;
    const bool plain = id.size() <= 40 && std::ranges::all_of(id, [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
    return plain ? shown_text(id) : L"";
}

}  // namespace

PickerRow picker_row(const SessionInfo &session, double now, std::string_view failedLink) {
    std::wstring tool = known_name(session.tool), folder = cleanName(session.nickname);
    if (folder.empty()) folder = cleanName(shown_text(session.folder));
    std::wstring state = status_text(session.status, false);
    if (session.status == Status::Attention) {
        const size_t questions = std::ranges::count_if(session.requests, &Request::question);
        const size_t permissions = session.requests.size() - questions;
        if (questions) state = std::to_wstring(questions) + (questions == 1 ? L" question" : L" questions");
        if (permissions)
            state = (questions ? state + L", " : L"") + std::to_wstring(permissions) +
                    (permissions == 1 ? L" permission request" : L" permission requests");
        double since = session.since;
        if (permissions == 1 && !questions) {
            const auto op = operation(session.requests.front());
            if (!op.empty()) {
                state = op + L" permission";
                since = session.requests.front().requested;
            }
        }
        const auto minutes = static_cast<long long>(std::max(0.0, now - since) / 60);
        state += minutes < 1    ? L", under 1 min"
                 : minutes < 60 ? L", " + std::to_wstring(minutes) + L" min"
                                : L", " + std::to_wstring(minutes / 60) + L" h";
    }
    if (!session.muted.empty()) {
        if (session.requests.empty()) state = L"Waiting quietly";
        else state += L", " + std::to_wstring(session.muted.size()) + L" muted";
    }
    if (session.slot != ChatSlot::Unassigned) {
        const bool first = session.slot == ChatSlot::A;
        const std::wstring key = session.hasKeyLight ? (first ? L"Left key" : L"Middle key")
                                                    : (first ? L"Chat A" : L"Chat B");
        state = key + (session.pinned ? L" (pinned), " : L", ") + state;
    }
    const auto link = sessionLink(session);
    const wchar_t *destination = !failedLink.empty() && link.uri == failedLink ? L"Link failed"
                               : link.destination == Destination::Chat        ? L"Chat link"
                               : link.destination == Destination::WaitingList ? L"Waiting list"
                                                                              : L"Check tab";
    return {tool.empty() ? L"unknown tool" : std::move(tool), folder.empty() ? L"folder not known" : std::move(folder),
            std::move(state), destination};
}

std::vector<PickerRow> PickerLabels::rows(const PickerView &view) {
    std::vector<PickerRow> lines;
    std::map<std::pair<std::wstring, std::wstring>, std::vector<size_t>> groups;
    const auto chat = [&](size_t i) -> const SessionInfo & {
        return i < view.rows.size() ? view.rows[i] : view.hidden[i - view.rows.size()];
    };
    for (size_t i = 0; i < view.rows.size() + view.hidden.size(); ++i) {
        const auto &row = lines.emplace_back(picker_row(chat(i), view.now, view.failedLink));
        // Compare the names after stripping invisible characters, including unknown names.
        groups[{row.tool, row.folder}].push_back(i);
    }
    const auto key = [&](size_t i) { return std::pair(chat(i).tool, chat(i).session); };
    decltype(letters_) next;
    for (const auto &[name, group] : groups) {
        std::set<size_t> used;
        // Reserve surviving letters first, even if a new arrival is now first in the list.
        for (size_t i : group) {
            const auto old = letters_.find(key(i));
            if (old != letters_.end() && used.insert(old->second).second) next.emplace(old->first, old->second);
        }
        if (group.size() == 1) continue;
        size_t free = 1;
        for (size_t i : group) {
            size_t &number = next[key(i)];
            if (!number) {
                while (used.contains(free)) ++free;
                number = free++;
            }
            std::wstring letter;
            for (size_t n = number; n; n = (n - 1) / 26)
                letter.insert(letter.begin(), static_cast<wchar_t>(L'A' + (n - 1) % 26));
            // Put the distinction first so that even a long folder name cannot push it out of view.
            lines[i].folder = L"[" + letter + L"] " + lines[i].folder;
        }
    }
    letters_ = std::move(next);
    lines.resize(view.rows.size());  // only the visible chats are drawn
    return lines;
}

std::wstring alert_text(const std::vector<SessionInfo> &waiting) {
    if (waiting.size() != 1) return std::to_wstring(waiting.size()) + L" AI sessions need you.";
    const Tool *tool = findTool(waiting[0].tool);
    return (tool ? std::wstring(tool->name) : L"An AI session") + L" needs you.";
}

static std::wstring picker_line(const PickerRow &row) {
    std::wstring line = row.tool;
    for (const auto *part : {&row.folder, &row.state, &row.destination})
        if (!part->empty()) line += L", " + *part;
    return line;
}

std::wstring picker_selection(const std::vector<PickerRow> &rows, size_t chosen) {
    if (chosen >= rows.size()) return {};
    return std::to_wstring(chosen + 1) + L" of " + std::to_wstring(rows.size()) + L", " + picker_line(rows[chosen]);
}

std::wstring picker_title(const std::vector<PickerRow> &rows, size_t chosen, bool simulated) {
    if (!simulated) return L"AI sessions";
    std::wstring text;
    for (size_t i = 0; i < rows.size(); i++)
        text += (i ? L"\n" : L"") + std::wstring(i == chosen ? L"> " : L"  ") + picker_line(rows[i]);
    return text;
}

size_t picker_first(size_t chosen, size_t shown) { return chosen < shown ? 0 : chosen + 1 - shown; }

std::wstring pressed_text(int key) {
    constexpr const wchar_t *kNames[] = {L"right key",     L"middle key",        L"left key",
                                         L"dial, pressed", L"dial, turned left", L"dial, turned right"};
    if (key < 0 || key >= static_cast<int>(std::size(kNames))) return {};
    return std::wstring(L"That was the ") + kNames[key] + L".";
}

namespace {

bool hasEnter(std::string_view text) {
    const auto chord = parseChord(text), enter = parseChord("Enter");
    return chord && std::ranges::find(chord->keys, enter->keys[0]) != chord->keys.end();
}

}  // namespace

std::wstring shortcut_problem(std::string_view text, bool forDictation) {
    if (text.find_first_not_of(' ') == std::string_view::npos) return L"There is no shortcut yet.";
    if (!parseChord(text))
        return L"\"" + shown_text(text) + L"\" is not a shortcut Tapalight knows. Names are written as in "
               L"Ctrl+Shift+D, RightCtrl, Tab, Esc or F5.";
    if (forDictation && hasEnter(text))
        return L"Dictation cannot use Enter: it could send the message, or approve something you have not read.";
    return {};
}

std::wstring real_key_problem(std::string_view text, const ScanCodes &layout) {
    const auto chord = parseChord(text);
    if (!chord || keypadKey(*chord, layout)) return {};
    const auto alone = [&](uint16_t key) {
        const auto sent = keypadKey({{key}}, layout);
        return !sent || sent->code;  // no modifier
    };
    const std::wstring why = L"The keypad has to send this one itself, and it can";
    if (std::ranges::count_if(chord->keys, alone) > 1)
        return why + L" send only one key besides Ctrl, Shift, Alt and Win.";
    return why + L"not send that key.";
}

std::wstring shortcut_warning(std::string_view text) {
    return hasEnter(text) ? findAction("enter", Kind::Key).warning : L"";
}

std::string typed_target(std::wstring_view text) {
    const auto trim = [&text] {
        while (text.starts_with(L' ')) text.remove_prefix(1);
        while (text.ends_with(L' ')) text.remove_suffix(1);
    };
    trim();
    if (text.size() > 1 && text.starts_with(L'"') && text.ends_with(L'"')) {
        text = text.substr(1, text.size() - 2);
        trim();
    }
    return utf8(text);
}

std::wstring target_problem(std::string_view target) {
    if (target.size() > kLongestText) return L"That is too long.";
    if (!safeTarget(target))
        return L"Give a whole path, such as C:\\Folder\\File.txt, or an address that begins with http:// or https://.";
    return {};
}

}  // namespace tl
