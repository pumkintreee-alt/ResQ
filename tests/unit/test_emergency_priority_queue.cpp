// test_emergency_priority_queue.cpp - tests for the custom binary min-heap
#include <algorithm>
#include <cstddef>
#include <random>
#include <string>
#include <vector>

#include "TestHelper.h"
#include "resq/core/EmergencyPriorityQueue.h"

using namespace resq;

namespace {

// Builds an emergency. `label` is stored in the description so a test can
// recognise which emergency came out.
Emergency makeEmergency(Priority priority, const std::string& label) {
    Emergency emergency;
    emergency.priority = priority;
    emergency.description = label;
    emergency.locationId = "test-location";
    return emergency;
}

// Inserts an emergency that MUST be accepted; records a failed check if the
// queue refuses it. (insert is [[nodiscard]], so tests cannot ignore refusals.)
Emergency insertAccepted(EmergencyPriorityQueue& queue, const Emergency& emergency) {
    const std::optional<Emergency> stored = queue.insert(emergency);
    CHECK(stored.has_value());
    return stored.has_value() ? *stored : Emergency();
}

void newQueueIsEmpty() {
    EmergencyPriorityQueue queue;
    CHECK(queue.empty());
    CHECK_EQ(queue.size(), static_cast<std::size_t>(0));
    CHECK(!queue.peek().has_value());
    CHECK(!queue.extractNext().has_value());  // extracting from empty is safe
    CHECK(queue.isValidHeap());
}

void insertAssignsIncreasingSequenceNumbersAndPendingStatus() {
    EmergencyPriorityQueue queue;
    const Emergency first = insertAccepted(queue, makeEmergency(Priority::Low, "a"));
    const Emergency second = insertAccepted(queue, makeEmergency(Priority::High, "b"));
    const Emergency third = insertAccepted(queue, makeEmergency(Priority::Medium, "c"));

    CHECK_EQ(first.sequence, 1);
    CHECK_EQ(second.sequence, 2);
    CHECK_EQ(third.sequence, 3);
    CHECK_EQ(first.id, makeEmergencyId(1));
    CHECK(first.status == EmergencyStatus::Pending);
    CHECK_EQ(queue.size(), static_cast<std::size_t>(3));
    CHECK(!queue.empty());
}

void peekReturnsNextEmergencyWithoutRemovingIt() {
    EmergencyPriorityQueue queue;
    insertAccepted(queue, makeEmergency(Priority::Low, "low"));
    insertAccepted(queue, makeEmergency(Priority::High, "high"));

    const std::optional<Emergency> peeked = queue.peek();
    CHECK(peeked.has_value());
    CHECK_EQ(peeked->description, std::string("high"));
    CHECK_EQ(queue.size(), static_cast<std::size_t>(2));  // nothing removed

    // Peeking twice gives the same answer.
    CHECK_EQ(queue.peek()->description, std::string("high"));
}

void extractionOrderFollowsPriority() {
    EmergencyPriorityQueue queue;
    insertAccepted(queue, makeEmergency(Priority::Low, "low"));
    insertAccepted(queue, makeEmergency(Priority::Medium, "medium"));
    insertAccepted(queue, makeEmergency(Priority::High, "high"));

    CHECK_EQ(queue.extractNext()->description, std::string("high"));
    CHECK_EQ(queue.extractNext()->description, std::string("medium"));
    CHECK_EQ(queue.extractNext()->description, std::string("low"));
    CHECK(queue.empty());
}

void equalPriorityIsServedFirstInFirstOut() {
    EmergencyPriorityQueue queue;
    const int howMany = 25;  // many equal items so the heap really reshuffles
    for (int number = 1; number <= howMany; ++number) {
        insertAccepted(queue, makeEmergency(Priority::High, std::to_string(number)));
    }

    // Must come out in arrival order 1, 2, 3, ...
    for (int number = 1; number <= howMany; ++number) {
        const std::optional<Emergency> next = queue.extractNext();
        CHECK(next.has_value());
        CHECK_EQ(next->sequence, number);
        CHECK_EQ(next->description, std::to_string(number));
    }
}

void blueprintTraceIsServedInTheDocumentedOrder() {
    // Blueprint section 8: arrivals E1 Low, E2 High, E3 Medium, E4 High,
    // E5 Low must be served E2, E4, E3, E1, E5.
    const std::vector<std::pair<std::string, Priority>> arrivals = {
        {"E1", Priority::Low},    {"E2", Priority::High}, {"E3", Priority::Medium},
        {"E4", Priority::High},   {"E5", Priority::Low}};
    const std::vector<std::string> expectedOrder = {"E2", "E4", "E3", "E1", "E5"};

    EmergencyPriorityQueue queue;
    for (const auto& arrival : arrivals) {
        insertAccepted(queue, makeEmergency(arrival.second, arrival.first));
    }

    for (const std::string& expected : expectedOrder) {
        CHECK_EQ(queue.extractNext()->description, expected);
    }
}

void lateHighPriorityOvertakesWaitingLowPriority() {
    EmergencyPriorityQueue queue;
    insertAccepted(queue, makeEmergency(Priority::Low, "waiting1"));
    insertAccepted(queue, makeEmergency(Priority::Low, "waiting2"));
    insertAccepted(queue, makeEmergency(Priority::High, "latecomer"));

    CHECK_EQ(queue.extractNext()->description, std::string("latecomer"));
    CHECK_EQ(queue.extractNext()->description, std::string("waiting1"));
    CHECK_EQ(queue.extractNext()->description, std::string("waiting2"));
}

void insertAndExtractCanBeInterleaved() {
    EmergencyPriorityQueue queue;
    insertAccepted(queue, makeEmergency(Priority::Low, "first"));
    CHECK_EQ(queue.extractNext()->description, std::string("first"));
    CHECK(queue.empty());

    insertAccepted(queue, makeEmergency(Priority::Medium, "m1"));
    insertAccepted(queue, makeEmergency(Priority::Low, "l1"));
    CHECK_EQ(queue.extractNext()->description, std::string("m1"));

    insertAccepted(queue, makeEmergency(Priority::High, "h1"));
    insertAccepted(queue, makeEmergency(Priority::Medium, "m2"));
    CHECK_EQ(queue.extractNext()->description, std::string("h1"));
    CHECK_EQ(queue.extractNext()->description, std::string("m2"));
    CHECK_EQ(queue.extractNext()->description, std::string("l1"));
    CHECK(queue.empty());
}

void sequenceNumbersAreNeverReusedAfterExtraction() {
    EmergencyPriorityQueue queue;
    insertAccepted(queue, makeEmergency(Priority::Low, "a"));
    insertAccepted(queue, makeEmergency(Priority::Low, "b"));
    queue.extractNext();
    queue.extractNext();
    CHECK(queue.empty());

    const Emergency afterwards = insertAccepted(queue, makeEmergency(Priority::Low, "c"));
    CHECK_EQ(afterwards.sequence, 3);  // continues counting, does not restart
}

void snapshotListsServiceOrderAndLeavesQueueUnchanged() {
    EmergencyPriorityQueue queue;
    insertAccepted(queue, makeEmergency(Priority::Low, "low"));
    insertAccepted(queue, makeEmergency(Priority::High, "high"));
    insertAccepted(queue, makeEmergency(Priority::Medium, "medium"));

    const std::vector<Emergency> snapshot = queue.snapshotInOrder();
    CHECK_EQ(snapshot.size(), static_cast<std::size_t>(3));
    CHECK_EQ(snapshot[0].description, std::string("high"));
    CHECK_EQ(snapshot[1].description, std::string("medium"));
    CHECK_EQ(snapshot[2].description, std::string("low"));

    // The real queue still has all three, still in the same order.
    CHECK_EQ(queue.size(), static_cast<std::size_t>(3));
    CHECK_EQ(queue.peek()->description, std::string("high"));
    CHECK(queue.isValidHeap());
}

// --- regression tests added by the code review -----------------------------

// Finding F1: an out-of-range priority (e.g. 99) used to be accepted and was
// then served BEFORE every genuine High emergency.
void insertRejectsInvalidPriorityAndLeavesQueueUntouched() {
    EmergencyPriorityQueue queue;
    const Priority invalidValues[] = {static_cast<Priority>(0), static_cast<Priority>(4),
                                      static_cast<Priority>(-1), static_cast<Priority>(99)};
    for (Priority invalid : invalidValues) {
        CHECK(!queue.insert(makeEmergency(invalid, "bogus")).has_value());
    }
    CHECK(queue.empty());

    // A rejected insert must not use up a sequence number.
    const Emergency valid = insertAccepted(queue, makeEmergency(Priority::Low, "ok"));
    CHECK_EQ(valid.sequence, kFirstSequenceNumber);
}

void invalidPriorityCanNeverOutrankGenuineHighPriority() {
    EmergencyPriorityQueue queue;
    insertAccepted(queue, makeEmergency(Priority::High, "genuine High"));
    CHECK(!queue.insert(makeEmergency(static_cast<Priority>(99), "bogus")).has_value());

    CHECK_EQ(queue.size(), static_cast<std::size_t>(1));
    CHECK_EQ(queue.extractNext()->description, std::string("genuine High"));
}

// Finding F4 (mutation M14): the old test could not notice if insert stopped
// forcing the status, because Pending is also the default value.
void insertForcesStatusPendingEvenIfCallerSetSomethingElse() {
    EmergencyPriorityQueue queue;
    Emergency alreadyCompleted = makeEmergency(Priority::Low, "x");
    alreadyCompleted.status = EmergencyStatus::Completed;

    const Emergency stored = insertAccepted(queue, alreadyCompleted);
    CHECK(stored.status == EmergencyStatus::Pending);
    CHECK(queue.peek()->status == EmergencyStatus::Pending);
}

// Finding F4 (mutation M11): every heap test relies on isValidHeap(), so we
// must prove the checker can actually answer "false".
void heapRuleCheckerAcceptsValidAndRejectsBrokenArrays() {
    Emergency high = makeEmergency(Priority::High, "high");
    Emergency medium = makeEmergency(Priority::Medium, "medium");
    Emergency low = makeEmergency(Priority::Low, "low");
    Emergency firstHigh = makeEmergency(Priority::High, "firstHigh");
    Emergency secondHigh = makeEmergency(Priority::High, "secondHigh");
    high.sequence = 1;
    medium.sequence = 2;
    low.sequence = 3;
    firstHigh.sequence = 4;
    secondHigh.sequence = 5;

    using Items = std::vector<Emergency>;
    CHECK(EmergencyPriorityQueue::satisfiesHeapRule(Items{}));               // empty
    CHECK(EmergencyPriorityQueue::satisfiesHeapRule(Items{low}));            // single
    CHECK(EmergencyPriorityQueue::satisfiesHeapRule(Items{high, low, medium}));

    CHECK(!EmergencyPriorityQueue::satisfiesHeapRule(Items{low, high}));     // child beats root
    CHECK(!EmergencyPriorityQueue::satisfiesHeapRule(Items{medium, low, high}));  // right child beats root
    CHECK(!EmergencyPriorityQueue::satisfiesHeapRule(Items{secondHigh, firstHigh}));  // FIFO broken
}

void heapRuleHoldsAfterEveryOperationAndMatchesSortedOrder() {
    // Randomised test with a FIXED seed, so it behaves the same every run.
    // `std::sort` is used here only as an independent "oracle" to compare
    // against; the queue itself never uses it.
    const unsigned int seed = 12345;
    const int operationCount = 300;
    std::mt19937 randomGenerator(seed);
    const Priority priorities[] = {Priority::Low, Priority::Medium, Priority::High};

    EmergencyPriorityQueue queue;
    std::vector<Emergency> inserted;

    for (int count = 0; count < operationCount; ++count) {
        const Priority chosen = priorities[randomGenerator() % 3];
        inserted.push_back(insertAccepted(queue, makeEmergency(chosen, std::to_string(count))));
        CHECK(queue.isValidHeap());
    }

    std::sort(inserted.begin(), inserted.end(), comesBefore);

    for (const Emergency& expected : inserted) {
        const std::optional<Emergency> actual = queue.extractNext();
        CHECK(actual.has_value());
        CHECK_EQ(actual->sequence, expected.sequence);
        CHECK(queue.isValidHeap());
    }
    CHECK(queue.empty());
}

}  // namespace

void runEmergencyPriorityQueueTests() {
    RUN_TEST(newQueueIsEmpty);
    RUN_TEST(insertAssignsIncreasingSequenceNumbersAndPendingStatus);
    RUN_TEST(peekReturnsNextEmergencyWithoutRemovingIt);
    RUN_TEST(extractionOrderFollowsPriority);
    RUN_TEST(equalPriorityIsServedFirstInFirstOut);
    RUN_TEST(blueprintTraceIsServedInTheDocumentedOrder);
    RUN_TEST(lateHighPriorityOvertakesWaitingLowPriority);
    RUN_TEST(insertAndExtractCanBeInterleaved);
    RUN_TEST(sequenceNumbersAreNeverReusedAfterExtraction);
    RUN_TEST(snapshotListsServiceOrderAndLeavesQueueUnchanged);
    RUN_TEST(heapRuleHoldsAfterEveryOperationAndMatchesSortedOrder);
    RUN_TEST(insertRejectsInvalidPriorityAndLeavesQueueUntouched);
    RUN_TEST(invalidPriorityCanNeverOutrankGenuineHighPriority);
    RUN_TEST(insertForcesStatusPendingEvenIfCallerSetSomethingElse);
    RUN_TEST(heapRuleCheckerAcceptsValidAndRejectsBrokenArrays);
}
