#include "core/alerts.h"

namespace tl {
namespace {

constexpr double kPatience = 5;  // seconds, in which a request may be answered or answer itself

}  // namespace

std::vector<std::uint64_t> Alerts::look(const std::vector<SessionInfo> &sessions, double now, AlertWhen when,
                                       const std::function<bool(const SessionInfo &)> &atHand, bool quiet) {
    decltype(handled_) handled;
    std::vector<std::uint64_t> told;
    for (const SessionInfo &session : sessions) {
        if (session.status != Status::Attention) continue;
        const std::pair key(session.tool, session.session);
        const auto before = handled_.find(key);
        const Request last = before == handled_.end() ? Request{-1, 0} : before->second;
        Request newest = last;
        for (const Request &request : session.requests) {
            if (request <= last || when == AlertWhen::Off) continue;
            if (when != AlertWhen::Away || !atHand(session)) {
                if (quiet || now - request.shownFrom < kPatience) continue;
                told.push_back(request.serial);
            }
            if (request > newest) newest = request;
        }
        handled.emplace(key, newest);
    }
    handled_ = std::move(handled);
    return told;
}

}  // namespace tl
