// test_main.cpp - runs every test group and reports a summary.
// Each new component adds one declaration and one call below.
#include <iostream>

#include "TestHelper.h"

void runEmergencyTests();
void runEmergencyPriorityQueueTests();
void runTestHelperSelfTests();
void runGraphTests();
void runDijkstraTests();
void runDispatchManagerTests();
void runTrafficTests();

int main() {
    std::cout << "=== ResQ unit tests ===\n";

    runEmergencyTests();
    runEmergencyPriorityQueueTests();
    runTestHelperSelfTests();
    runGraphTests();
    runDijkstraTests();
    runDispatchManagerTests();
    runTrafficTests();

    const resq_test::TestCounters& result = resq_test::counters();
    std::cout << "\n" << result.testsRun << " tests, " << result.checks
              << " checks, " << result.failedChecks << " failed checks.\n";

    if (result.testsFailed == 0) {
        std::cout << "ALL TESTS PASSED\n";
        return 0;
    }
    std::cout << result.testsFailed << " TEST(S) FAILED\n";
    return 1;
}
