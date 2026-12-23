#include "core/looks.h"

namespace tl {

std::optional<Look> Looks::of(Status status) const {
    switch (status) {
        case Status::Running: return running;
        case Status::Attention: return attention;
        case Status::Done: return done;
        case Status::Failed: return failed;
        case Status::Idle: break;
    }
    return std::nullopt;
}

Record paint(const Record &original, Look look) {
    Record record = original;
    record[0x10] = look.mode;
    record[0x11] = 0;
    record[0x14] = look.r;
    record[0x15] = look.g;
    record[0x16] = look.b;
    return record;
}

bool shows(const Record &record, Look look) { return paint(record, look) == record; }

}  // namespace tl
