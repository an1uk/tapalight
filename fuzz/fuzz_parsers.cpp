// libFuzzer target for what Tapalight reads from outside itself: JSON, what an AI tool hands the hook, the hook's
// messages and the keypad's replies. Besides crashes it looks for JSON that is read but cannot be read again once
// written, for a hook message that is not one plain object, and for a key packet that is anything but a write of
// one key. A tool's own settings that are not JSON are read by that tool's own files, and fuzzed by a target
// of that tool's own beside this one.
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

#include "core/json.h"
#include "core/packets.h"
#include "core/status.h"
#include "hook/message.h"
#include "tools/list.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const std::string_view text(reinterpret_cast<const char *>(data), size);

    if (const auto json = tl::parseJson(text)) {
        const std::string written = tl::writeJson(*json, "\n");
        const auto again = tl::parseJson(written);
        if (!again || tl::writeJson(*again, "\n") != written) std::abort();
    }
    tl::parseEvent(text);

    // What an AI tool hands the hook. Whatever it is, the hook says nothing, or one object of plain names and
    // values that the app can read. An empty task of two bytes becomes "unknown", hence four times the size.
    for (const tl::HookTool &tool : tl::kHookTools) {
        const std::string said = tl::hook::message(text, tool);
        if (said.empty()) continue;
        if (said.size() > 4 * size + 64) std::abort();
        for (const char c : said)
            if (!isalnum(static_cast<unsigned char>(c)) &&
                std::string_view("_.:-\"{}[],").find(c) == std::string_view::npos)
                std::abort();
        auto object = tl::parseJson(said);
        if (!object || object->kind != tl::Json::Kind::Object) std::abort();
        const auto event = tl::parseEvent(said);
        if (event.has_value() != (object->find("hook_event_name") && object->find("session_id"))) std::abort();
        if (event && event->tool != tool.id) std::abort();
    }

    tl::Packet reply{};
    std::copy_n(data, std::min(size, reply.size()), reply.begin());
    tl::parseReply(reply, size > 64 ? data[64] : 0x10, size > 65 ? data[65] : 0);

    // Whatever the records are, the only key packet that may come out is a write (0x10) of that key.
    if (size >= 1 + 2 * sizeof(tl::Record)) {
        tl::Record record, original;
        std::copy_n(data + 1, record.size(), record.begin());
        std::copy_n(data + 1 + record.size(), original.size(), original.begin());
        const int key = data[0] % (tl::kKeys + 1);  // one too many, which must be refused
        try {
            const tl::Packet packet = tl::writeKeyPacket(key, record, original);
            if (key >= tl::kKeys || packet[6] != 0x10 || packet[7] != key) std::abort();
            if (record != original && record != tl::neutral(key, original)) std::abort();
        } catch (const std::invalid_argument &) {
        }
    }
    return 0;
}
