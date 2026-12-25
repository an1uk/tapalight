#include "core/alerts.h"

namespace tl {
namespace {

constexpr double kPatience = 5;  // seconds, in which a request may be answered or answer itself

}  // namespace

std::vector<SessionInfo> Alerts::look(const std::vector<SessionInfo> &sessions, double now, AlertWhen when,
                                      const std::function<bool(const SessionInfo &)> &atHand) {
    std::map<std::pair<std::string, std::string>, Wait> waits;  // without those that are gone
    std::vector<SessionInfo> told;
    for (const SessionInfo &session : sessions) {
        const std::pair key(session.tool, session.session);
        const auto before = waits_.find(key);
        Wait wait = before == waits_.end() ? Wait{} : before->second;
        if (session.status == Status::Attention) {
            // An older one, seen again once a newer is answered, was handled with it.
            if (session.asked > wait.asked) wait = {session.asked, false};
            if (!wait.handled && when == AlertWhen::Away) wait.handled = atHand(session);
            if (!wait.handled && when != AlertWhen::Off && now - session.asked >= kPatience) {
                wait.handled = true;
                told.push_back(session);
            }
        }
        waits.emplace(key, wait);
    }
    waits_ = std::move(waits);
    return told;
}

}  // namespace tl
