// Runs the native tests. An argument runs only the tests whose names contain it.
#include <cstdio>
#include <exception>
#include <string>

#include "check.h"

int wmain(int argc, wchar_t **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash must not swallow what was already reported
    const std::wstring filter = argc > 1 ? argv[1] : L"";
    int run = 0, failures = 0;
    for (const auto &test : tl::test::cases()) {
        const std::string name = test.name;  // test names are C++ identifiers, so ASCII
        if (std::wstring(name.begin(), name.end()).find(filter) == std::wstring::npos) continue;
        ++run;
        tl::test::current = test.name;
        tl::test::failed = false;
        try {
            test.run();
        } catch (const tl::test::Stop &) {
        } catch (const std::exception &e) {
            tl::test::fail(test.file, test.line, e.what());
        } catch (...) {
            tl::test::fail(test.file, test.line, "threw something that is not a std::exception");
        }
        if (tl::test::failed) ++failures;
    }
    std::printf("%d tests run, %d failed\n", run, failures);
    if (run == 0) {
        std::printf(filter.empty() ? "No tests are registered.\n" : "No test name contains that.\n");
        return 1;
    }
    return failures ? 1 : 0;
}
