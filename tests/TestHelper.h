// TestHelper.h
// ---------------------------------------------------------------------------
// A deliberately tiny test helper, so the project needs no external download.
//
//   CHECK(condition)        -> records a failure if the condition is false
//   CHECK_EQ(actual, wanted)-> same, and prints both values on failure
//   RUN_TEST(function)      -> runs one test function and prints PASS / FAIL
//
// Later we can switch to doctest without changing what the tests check.
// ---------------------------------------------------------------------------
#ifndef RESQ_TEST_HELPER_H
#define RESQ_TEST_HELPER_H

#include <iostream>
#include <string>

namespace resq_test {

struct TestCounters {
    int checks = 0;
    int failedChecks = 0;
    int testsRun = 0;
    int testsFailed = 0;
};

inline TestCounters& counters() {
    static TestCounters instance;
    return instance;
}

inline void runTest(const std::string& name, void (*testFunction)()) {
    const int failedBefore = counters().failedChecks;
    testFunction();
    ++counters().testsRun;
    if (counters().failedChecks == failedBefore) {
        std::cout << "[ PASS ] " << name << "\n";
    } else {
        ++counters().testsFailed;
        std::cout << "[ FAIL ] " << name << "\n";
    }
}

// Compares two values. Because this is a FUNCTION, each argument expression is
// evaluated exactly once (a macro would paste it twice, once for the test and
// once for the failure message, which breaks expressions with side effects such
// as queue.extractNext()).
template <typename Actual, typename Wanted>
void checkEqual(const Actual& actual, const Wanted& wanted,
                const char* actualText, const char* wantedText,
                const char* file, int line) {
    ++counters().checks;
    if (!(actual == wanted)) {
        ++counters().failedChecks;
        std::cerr << "    " << file << ":" << line << "  CHECK_EQ failed: "
                  << actualText << " == " << wantedText
                  << "   (actual: " << actual << ", wanted: " << wanted << ")\n";
    }
}

}  // namespace resq_test

#define CHECK(condition)                                                      \
    do {                                                                      \
        ++resq_test::counters().checks;                                       \
        if (!(condition)) {                                                   \
            ++resq_test::counters().failedChecks;                             \
            std::cerr << "    " << __FILE__ << ":" << __LINE__                \
                      << "  CHECK failed: " #condition "\n";                  \
        }                                                                     \
    } while (false)

#define CHECK_EQ(actual, wanted) \
    resq_test::checkEqual((actual), (wanted), #actual, #wanted, __FILE__, __LINE__)

#define RUN_TEST(testFunction) resq_test::runTest(#testFunction, testFunction)

#endif  // RESQ_TEST_HELPER_H
