#include "app/labels.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "core/text.h"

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

std::wstring tool_row_text(Link link, std::string_view problem, std::optional<double> secondsSinceHeard) {
    if (link == Link::Problem) return L"Problem: " + shown_text(problem);
    if (link == Link::NotConnected) return L"Not connected";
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

std::wstring window_problem_text(const std::string &action, const std::optional<std::string> &engine,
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
    if (engine && *engine != action && !ofATool(*engine)) add(shown_text(*engine));
    for (const auto &[name, message] : tools) add(name + L": " + shown_text(message));
    return all;
}

std::wstring menu_text(std::string_view problem) {
    constexpr size_t kMost = 80, kHead = 30;
    std::wstring text = shown_text(problem);
    if (text.size() > kMost) {
        // The start says which file and the end what is wrong with it, so the middle goes.
        size_t head = kHead, tail = text.size() - (kMost - kHead - 1);
        if (text[head - 1] >= 0xD800 && text[head - 1] <= 0xDBFF) head--;
        if (text[tail] >= 0xDC00 && text[tail] <= 0xDFFF) tail++;
        text = text.substr(0, head) + L'\u2026' + text.substr(tail);
    }
    for (size_t at = text.find(L'&'); at != std::wstring::npos; at = text.find(L'&', at + 2)) text.insert(at, 1, L'&');
    return text;
}

}  // namespace tl
