// The native tests' harness: TEST, CHECK, REQUIRE and CHECK_THROWS. main.cpp runs what TEST registers.
#pragma once
#include <cstdio>
#include <vector>

namespace tl::test {

struct Case {
    const char *name, *file;
    int line;
    void (*run)();
};

inline std::vector<Case> &cases() {
    static std::vector<Case> all;
    return all;
}

struct Register {
    Register(const char *name, const char *file, int line, void (*run)()) { cases().push_back({name, file, line, run}); }
};

// The test being run, and whether it has failed yet.
inline const char *current = "";
inline bool failed = false;

inline void fail(const char *file, int line, const char *what) {
    failed = true;
    std::printf("FAIL %s (%s:%d): %s\n", current, file, line, what);
}

// Thrown by REQUIRE to leave a test that cannot go on.
struct Stop {};

}  // namespace tl::test

#define TEST(name)                                                                                      \
    static void test_##name();                                                                          \
    static const tl::test::Register register_##name{#name, __FILE__, __LINE__, test_##name};            \
    static void test_##name()

// Variadic, so that a condition may hold commas outside brackets.
#define CHECK(...) ((__VA_ARGS__) ? (void)0 : tl::test::fail(__FILE__, __LINE__, "CHECK(" #__VA_ARGS__ ")"))

#define REQUIRE(...)                                                                                    \
    do {                                                                                                \
        if (!(__VA_ARGS__)) {                                                                           \
            tl::test::fail(__FILE__, __LINE__, "REQUIRE(" #__VA_ARGS__ ")");                            \
            throw tl::test::Stop{};                                                                     \
        }                                                                                               \
    } while (false)

#define CHECK_THROWS(expr, Type)                                                                        \
    do {                                                                                                \
        try {                                                                                           \
            (void)(expr);                                                                               \
            tl::test::fail(__FILE__, __LINE__, #expr " did not throw " #Type);                          \
        } catch (const tl::test::Stop &) {                                                              \
            throw;  /* a REQUIRE inside expr failed: leave the test */                                  \
        } catch (const Type &) {                                                                        \
        } catch (...) {                                                                                 \
            tl::test::fail(__FILE__, __LINE__, #expr " threw something other than " #Type);             \
        }                                                                                               \
    } while (false)
