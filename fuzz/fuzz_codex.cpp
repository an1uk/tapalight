// libFuzzer target for Codex's config.toml, which Tapalight only reads: whether its hooks are trusted there, and
// who answers its requests for permission. Besides crashes it looks for an answer that tools/codex_rules.h rules out.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "tools/codex_rules.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (const char *rule = tl::codex::brokenRule({reinterpret_cast<const char *>(data), size})) {
        std::fprintf(stderr, "Codex's reader %s\n", rule);
        std::abort();
    }
    return 0;
}
