// Which chats to tell the user of as they wait: once for each request, and not of one that is answered at once.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/config.h"
#include "core/status.h"

namespace tl {

class Alerts {
public:
    // Returns the serials of requests due now, given all visible sessions. atHand says whether the app of
    // that one, or a place it may run in, is in front: with AlertWhen::Away it is then not told of, now or later, as the
    // user may have seen it. That is only asked for AlertWhen::Away and one that waits. Quiet: tells of none for now,
    // and only notes what is in front.
    std::vector<std::uint64_t> look(const std::vector<SessionInfo> &sessions, double now, AlertWhen when,
                                    const std::function<bool(const SessionInfo &)> &atHand, bool quiet = false);

private:
    // Every earlier visible request has also had its five seconds or been seen in the foreground.
    std::map<std::pair<std::string, std::string>, Request> handled_;
};

}  // namespace tl
