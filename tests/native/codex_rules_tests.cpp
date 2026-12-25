// The rules that fuzz/fuzz_codex.cpp asks of Codex's readers, asked here of a few inputs and of readers that are
// wrong: the fuzzer runs only on GitHub.
#include <span>
#include <string>
#include <string_view>

#include "check.h"
#include "tools/codex_rules.h"

using namespace tl;

namespace {

const std::string kPath = "C:\\Users\\someone\\.codex\\hooks.json";
const char kDouble = 4;  // the keys in double quotes
const std::string kStop = "[hooks.state.'" + kPath + ":stop:0:0']\ntrusted_hash = \"sha256:ab12\"";

// An input as the fuzzer gives it. A hook's byte of 2 is Stop, group 0, hook 0; 0 is SessionStart.
std::string input(std::string_view path, std::string_view toml, char hooks = 1, char first = 2, char second = 0,
                  char third = 0) {
    return std::string{hooks, first, second, third} + std::string(path) + "\n" + std::string(toml);
}

std::string_view rule(const char *broken) { return broken ? broken : ""; }

}  // namespace

TEST(codexs_readers_keep_the_fuzzers_rules_for_a_few_inputs) {
    const std::string inputs[] = {
        "",
        input("", ""),
        input(kPath, "", 0),
        input(kPath, kStop + "\n"),
        input(kPath, kStop + "\nenabled = false"),
        input(kPath, kStop, 2, 2, 0),
        input(kPath, "model = \"x\""),  // a setting that ends with the text
        input(kPath, "approvals_reviewer = \"auto_review\"\nx = [", 3, 0, 0x15, 0x2A),
        input(kPath, "x = \"\"\"\n" + kStop, 2 | kDouble, 1, 3),
        input("C:\\it's\\hooks.json", kStop, 1 | kDouble),
        input("C:\\it's\\hooks.json", kStop),  // cannot stand between single quotes
        input("\xFF\\hooks.json", "[hooks.state.'\xFF:stop:0:0']\ntrusted_hash = 'x'"),  // not UTF-8
        input("\\\\?\\UNC\\server\\share\\hooks.json", "profile = \"work\"\r\n", 1 | kDouble),
        input("C:\\a\"b\\hooks.json", "[hooks.state.\"C:\\", 1 | kDouble),
    };
    for (const std::string &in : inputs) {
        const std::string_view broken = rule(codex::brokenRule(in));
        if (!broken.empty()) std::printf("     the rule broken: %s\n", std::string(broken).c_str());
        CHECK(broken == "");
    }
}

TEST(a_reader_that_trusts_where_there_are_no_hooks_is_caught) {
    const auto always = [](std::string_view, std::wstring_view, std::span<const HookPlace>) { return true; };
    CHECK(rule(codex::brokenRule(input(kPath, ""), always)) == "trusts hooks when there are none");
}

TEST(a_reader_that_trusts_without_a_hash_is_caught) {
    const auto asked = [](std::string_view, std::wstring_view, std::span<const HookPlace> hooks) {
        return !hooks.empty();
    };
    CHECK(rule(codex::brokenRule(input(kPath, ""), asked)) == "trusts hooks where no trusted hash is written");
}

TEST(a_reader_that_never_trusts_is_caught) {
    const auto never = [](std::string_view, std::wstring_view, std::span<const HookPlace>) { return false; };
    CHECK(rule(codex::brokenRule(input(kPath, ""), never)) == "does not trust what Codex would write");
    CHECK(rule(codex::brokenRule(input(kPath, "", 1 | kDouble), never)) == "does not trust what Codex would write");
    // Nothing is asked where the key could not be written, or of no hooks.
    CHECK(rule(codex::brokenRule(input("C:\\it's\\hooks.json", ""), never)) == "");
    CHECK(rule(codex::brokenRule(input("\xFF", "", 1 | kDouble), never)) == "");
    CHECK(rule(codex::brokenRule(input(kPath, "", 0), never)) == "");
}

TEST(a_reader_that_overlooks_a_hook_turned_off_is_caught) {
    const auto blind = [](std::string_view toml, std::wstring_view file, std::span<const HookPlace> hooks) {
        std::string on(toml);
        for (size_t at; (at = on.find("enabled")) != std::string::npos;) on.replace(at, 7, "ignored");
        return codex::trusts(on, file, hooks);
    };
    CHECK(rule(codex::brokenRule(input(kPath, ""), blind)) ==
          "trusts otherwise once the same hooks, turned off, are written after");
}

TEST(a_reader_that_asks_about_the_first_hook_only_is_caught) {
    const auto first = [](std::string_view toml, std::wstring_view file, std::span<const HookPlace> hooks) {
        return codex::trusts(toml, file, hooks.first(hooks.empty() ? 0 : 1));
    };
    CHECK(rule(codex::brokenRule(input(kPath, kStop + "\n", 2, 2, 0), first)) ==
          "trusts all the hooks but not each, or each but not all");
}

TEST(a_reader_of_trust_that_needs_a_line_end_is_caught) {
    const auto lined = [](std::string_view toml, std::wstring_view file, std::span<const HookPlace> hooks) {
        return toml.ends_with('\n') && codex::trusts(toml, file, hooks);
    };
    CHECK(rule(codex::brokenRule(input(kPath, kStop), lined)) ==
          "trusts otherwise after a line end or another table at the end");
}

TEST(a_reader_that_says_codex_reviews_unasked_is_caught) {
    const auto always = [](std::string_view) { return true; };
    CHECK(rule(codex::brokenRule(input(kPath, "model = \"x\"\n"), codex::trusts, always)) ==
          "says Codex reviews its own requests where the settings do not");
}

TEST(a_reader_of_who_reviews_that_needs_a_line_end_is_caught) {
    const auto lined = [](std::string_view toml) { return toml.ends_with('\n') && codex::reviewsItself(toml); };
    CHECK(rule(codex::brokenRule(input(kPath, "approvals_reviewer = \"auto_review\""), codex::trusts, lined)) ==
          "says otherwise who reviews after a line end or another table at the end");
}
