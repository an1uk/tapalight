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
    // user may have seen it. That is only asked for AlertWhen::Away and one that waits. Quiet: tells of none for now,
    // and only notes what is in front.
    std::vector<SessionInfo> look(const std::vector<SessionInfo> &sessions, double now, AlertWhen when,
                                  const std::function<bool(const SessionInfo &)> &atHand, bool quiet = false);

private:
    // By tool and session, when the newest request was made that needs no more telling. An older one may be seen again.
    std::map<std::pair<std::string, std::string>, double> handled_;
};

}  // namespace tl
