#include "core/alerts.h"

namespace tl {
namespace {

constexpr double kPatience = 5;  // seconds, in which a request may be answered or answer itself

}  // namespace

std::vector<SessionInfo> Alerts::look(const std::vector<SessionInfo> &sessions, double now, AlertWhen when,
                                      const std::function<bool(const SessionInfo &)> &atHand, bool quiet) {
    std::map<std::pair<std::string, std::string>, double> handled;  // without the sessions that are gone
    std::vector<SessionInfo> told;
    for (const SessionInfo &session : sessions) {
        const std::pair key(session.tool, session.session);
        const auto before = handled_.find(key);
        double last = before == handled_.end() ? -1 : before->second;
        if (session.status == Status::Attention && session.asked > last && when != AlertWhen::Off) {
            if (when == AlertWhen::Away && atHand(session)) {
                last = session.asked;
            } else if (!quiet && now - session.asked >= kPatience) {
                last = session.asked;
                told.push_back(session);
            }
        }
        handled.emplace(key, last);
    }
    handled_ = std::move(handled);
    return told;
}

}  // namespace tl
