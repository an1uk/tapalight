#include "app/labels.h"

#include <cmath>
#include <stdexcept>

#include "core/text.h"

namespace tl {

std::wstring shown_text(std::string_view text) {
    try {
        return wide(text);
    } catch (const std::invalid_argument &) {
        // Only what Windows or the library said can be anything else; its plain letters still read.
        return std::wstring(text.begin(), text.end());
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

}  // namespace tl
