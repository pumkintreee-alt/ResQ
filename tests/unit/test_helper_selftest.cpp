// test_helper_selftest.cpp - tests for the test helper itself.
// A test framework that misbehaves can hide or invent failures, so we test it.
#include <iostream>
#include <sstream>

#include "TestHelper.h"

namespace {

int evaluationCount = 0;

// A value-producing function with a visible side effect: it counts its calls.
// Real tests do things like CHECK_EQ(queue.extractNext()->id, ...), where an
// extra evaluation would silently remove a second element from the queue.
int countedValue() {
    ++evaluationCount;
    return 1;
}

void checkEqEvaluatesEachArgumentExactlyOnceEvenWhenItFails() {
    // Remember the counters, and hide the (deliberate) failure message.
    const resq_test::TestCounters savedCounters = resq_test::counters();
    std::ostringstream hiddenOutput;
    std::streambuf* originalErrorBuffer = std::cerr.rdbuf(hiddenOutput.rdbuf());

    evaluationCount = 0;
    CHECK_EQ(countedValue(), 2);  // deliberately FAILS (1 != 2)

    // Restore the output and forget the deliberate failure.
    std::cerr.rdbuf(originalErrorBuffer);
    resq_test::counters() = savedCounters;

    CHECK_EQ(evaluationCount, 1);
}

void checkEqPassesForEqualValuesAndEvaluatesOnce() {
    evaluationCount = 0;
    CHECK_EQ(countedValue(), 1);
    CHECK_EQ(evaluationCount, 1);
}

}  // namespace

void runTestHelperSelfTests() {
    RUN_TEST(checkEqEvaluatesEachArgumentExactlyOnceEvenWhenItFails);
    RUN_TEST(checkEqPassesForEqualValuesAndEvaluatesOnce);
}
