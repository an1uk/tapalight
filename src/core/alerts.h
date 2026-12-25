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
    // To be called often, with all the sessions there are; returns those to tell of now. atHand says whether the app of
    // that one, or a place it may run in, is in front: with AlertWhen::Away it is then not told of, now or later, as the
    // user may have seen it. That is only asked for AlertWhen::Away and one that waits.
    std::vector<SessionInfo> look(const std::vector<SessionInfo> &sessions, double now, AlertWhen when,
                                  const std::function<bool(const SessionInfo &)> &atHand);

private:
    struct Wait {
        double asked = -1;
        bool handled = false;
    };
    std::map<std::pair<std::string, std::string>, Wait> waits_;  // by tool and session
};

}  // namespace tl
