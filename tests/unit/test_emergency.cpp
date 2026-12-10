// test_emergency.cpp - tests for Emergency.h / Emergency.cpp
#include <string>

#include "TestHelper.h"
#include "resq/domain/Emergency.h"

using namespace resq;

namespace {

// Small helper: build an emergency with only the fields the rule looks at.
Emergency makeEmergency(Priority priority, int sequence) {
    Emergency emergency;
    emergency.priority = priority;
    emergency.sequence = sequence;
    return emergency;
}

void higherPriorityComesBeforeLowerPriority() {
    // Even though `low` arrived first (sequence 1), `high` must win.
    const Emergency low = makeEmergency(Priority::Low, 1);
    const Emergency medium = makeEmergency(Priority::Medium, 2);
    const Emergency high = makeEmergency(Priority::High, 3);

    CHECK(comesBefore(high, medium));
    CHECK(comesBefore(high, low));
    CHECK(comesBefore(medium, low));

    CHECK(!comesBefore(low, high));
    CHECK(!comesBefore(low, medium));
    CHECK(!comesBefore(medium, high));
}

void equalPriorityEarlierSequenceComesFirst() {
    const Emergency earlier = makeEmergency(Priority::Medium, 4);
    const Emergency later = makeEmergency(Priority::Medium, 9);

    CHECK(comesBefore(earlier, later));
    CHECK(!comesBefore(later, earlier));
}

void anEmergencyDoesNotComeBeforeItself() {
    // A strict ordering must be irreflexive, otherwise heap swaps could loop.
    const Emergency emergency = makeEmergency(Priority::High, 5);
    CHECK(!comesBefore(emergency, emergency));
}

void priorityTextRoundTrip() {
    const Priority all[] = {Priority::Low, Priority::Medium, Priority::High};
    for (Priority priority : all) {
        Priority parsed = Priority::Low;
        const std::string text = priorityToString(priority);
        CHECK(priorityFromString(text, parsed));
        CHECK(parsed == priority);
    }
}

void priorityParsingIgnoresCaseAndRejectsUnknownText() {
    Priority parsed = Priority::Low;
    CHECK(priorityFromString("hIgH", parsed));
    CHECK(parsed == Priority::High);

    // Invalid input must be rejected and must NOT change the output value.
    parsed = Priority::Medium;
    CHECK(!priorityFromString("urgent", parsed));
    CHECK(!priorityFromString("", parsed));
    CHECK(parsed == Priority::Medium);
}

void statusTextIsReadable() {
    CHECK_EQ(statusToString(EmergencyStatus::Pending), std::string("Pending"));
    CHECK_EQ(statusToString(EmergencyStatus::Assigned), std::string("Assigned"));
    CHECK_EQ(statusToString(EmergencyStatus::EnRoute), std::string("En Route"));
    CHECK_EQ(statusToString(EmergencyStatus::Completed), std::string("Completed"));
}

// Finding F2: makeEmergencyId(-1) used to return the malformed "EM-00-1" and
// makeEmergencyId(0) returned "EM-0000" for an emergency that was never queued.
void noEmergencyIdExistsForSequenceNumbersThatWereNeverIssued() {
    CHECK_EQ(makeEmergencyId(0), std::string(""));
    CHECK_EQ(makeEmergencyId(-1), std::string(""));
    CHECK(!makeEmergencyId(kFirstSequenceNumber).empty());
}

void onlyLowMediumAndHighAreValidPriorities() {
    CHECK(isValidPriority(Priority::Low));
    CHECK(isValidPriority(Priority::Medium));
    CHECK(isValidPriority(Priority::High));
    CHECK(!isValidPriority(static_cast<Priority>(0)));
    CHECK(!isValidPriority(static_cast<Priority>(4)));
    CHECK(!isValidPriority(static_cast<Priority>(-1)));
    CHECK(!isValidPriority(static_cast<Priority>(99)));
}

void emergencyIdIsBuiltFromSequence() {
    // Built from the named constants, so this test survives a format change.
    const std::string id = makeEmergencyId(7);
    CHECK(id.rfind(kEmergencyIdPrefix, 0) == 0);  // starts with the prefix
    CHECK_EQ(id.size(), std::string(kEmergencyIdPrefix).size() +
                            static_cast<std::size_t>(kEmergencyIdDigits));
    CHECK(id.back() == '7');
    CHECK(makeEmergencyId(7) != makeEmergencyId(8));
}

}  // namespace

void runEmergencyTests() {
    RUN_TEST(higherPriorityComesBeforeLowerPriority);
    RUN_TEST(equalPriorityEarlierSequenceComesFirst);
    RUN_TEST(anEmergencyDoesNotComeBeforeItself);
    RUN_TEST(priorityTextRoundTrip);
    RUN_TEST(priorityParsingIgnoresCaseAndRejectsUnknownText);
    RUN_TEST(statusTextIsReadable);
    RUN_TEST(emergencyIdIsBuiltFromSequence);
    RUN_TEST(noEmergencyIdExistsForSequenceNumbersThatWereNeverIssued);
    RUN_TEST(onlyLowMediumAndHighAreValidPriorities);
}
