// dsa_report.cpp
// ---------------------------------------------------------------------------
// Runs real scenarios against the real code and prints a Markdown table with
// Test name | Input | Expected | Actual | Result.
//
// IMPORTANT: the "Actual" column is produced by the code under test at run
// time. It is never typed in by hand. The unit-test suite (resq_tests) stays
// the main safety net; this program exists to give a readable report.
// ---------------------------------------------------------------------------
#include <algorithm>
#include <iostream>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "resq/core/EmergencyPriorityQueue.h"
#include "resq/domain/Emergency.h"

using namespace resq;

namespace {

int passedRows = 0;
int failedRows = 0;

void record(const std::string& name, const std::string& input,
            const std::string& expected, const std::string& actual) {
    const bool passed = (expected == actual);
    passed ? ++passedRows : ++failedRows;
    std::cout << "| " << name << " | " << input << " | " << expected << " | "
              << actual << " | " << (passed ? "PASS" : "**FAIL**") << " |\n";
}

std::string yesNo(bool value) { return value ? "true" : "false"; }

Emergency make(Priority priority, const std::string& label) {
    Emergency emergency;
    emergency.priority = priority;
    emergency.description = label;
    emergency.locationId = "report-location";
    return emergency;
}

// Inserts and returns the stored copy (empty Emergency if refused).
Emergency add(EmergencyPriorityQueue& queue, const Emergency& emergency) {
    const std::optional<Emergency> stored = queue.insert(emergency);
    return stored.has_value() ? *stored : Emergency();
}

// Extracts everything and joins the descriptions, e.g. "E2,E4,E3".
std::string drain(EmergencyPriorityQueue& queue) {
    std::string result;
    while (!queue.empty()) {
        if (!result.empty()) result += ",";
        result += queue.extractNext()->description;
    }
    return result;
}

}  // namespace

int main() {
    std::cout << "| Test name | Input | Expected | Actual | Result |\n";
    std::cout << "|---|---|---|---|---|\n";

    {   // R01
        EmergencyPriorityQueue queue;
        const std::string actual = "empty=" + yesNo(queue.empty()) +
            ", size=" + std::to_string(queue.size()) +
            ", peek=" + (queue.peek() ? "value" : "none") +
            ", extract=" + (queue.extractNext() ? "value" : "none");
        record("R01 empty queue", "new queue, then peek and extract",
               "empty=true, size=0, peek=none, extract=none", actual);
    }
    {   // R02
        EmergencyPriorityQueue queue;
        add(queue, make(Priority::Low, "low"));
        add(queue, make(Priority::Medium, "medium"));
        add(queue, make(Priority::High, "high"));
        record("R02 priority order", "insert Low, Medium, High; extract all",
               "high,medium,low", drain(queue));
    }
    {   // R03
        EmergencyPriorityQueue queue;
        for (const char* label : {"A", "B", "C", "D", "E"}) {
            add(queue, make(Priority::High, label));
        }
        record("R03 equal-priority FIFO", "insert High A,B,C,D,E; extract all",
               "A,B,C,D,E", drain(queue));
    }
    {   // R04
        EmergencyPriorityQueue queue;
        add(queue, make(Priority::Low, "E1"));
        add(queue, make(Priority::High, "E2"));
        add(queue, make(Priority::Medium, "E3"));
        add(queue, make(Priority::High, "E4"));
        add(queue, make(Priority::Low, "E5"));
        record("R04 blueprint trace",
               "arrivals E1 Low, E2 High, E3 Medium, E4 High, E5 Low",
               "E2,E4,E3,E1,E5", drain(queue));
    }
    {   // R05
        EmergencyPriorityQueue queue;
        add(queue, make(Priority::Low, "waiting1"));
        add(queue, make(Priority::Low, "waiting2"));
        add(queue, make(Priority::High, "latecomer"));
        record("R05 late High overtakes Low", "Low, Low, then High arrives",
               "latecomer,waiting1,waiting2", drain(queue));
    }
    {   // R06
        EmergencyPriorityQueue queue;
        add(queue, make(Priority::Low, "low"));
        add(queue, make(Priority::High, "high"));
        const std::size_t before = queue.size();
        const std::string peeked = queue.peek()->description;
        const std::string peekedAgain = queue.peek()->description;
        const std::string actual = "peek=" + peeked + "/" + peekedAgain +
            ", size " + std::to_string(before) + "->" + std::to_string(queue.size());
        record("R06 peek does not remove", "insert Low, High; peek twice",
               "peek=high/high, size 2->2", actual);
    }
    {   // R07
        EmergencyPriorityQueue queue;
        std::string log;
        add(queue, make(Priority::Low, "first"));
        log += queue.extractNext()->description + ";";
        add(queue, make(Priority::Medium, "m1"));
        add(queue, make(Priority::Low, "l1"));
        log += queue.extractNext()->description + ";";
        add(queue, make(Priority::High, "h1"));
        add(queue, make(Priority::Medium, "m2"));
        log += drain(queue);
        record("R07 interleaved insert/extract",
               "ins Low first; ext; ins Med m1, Low l1; ext; ins High h1, Med m2; ext all",
               "first;m1;h1,m2,l1", log);
    }
    {   // R08
        EmergencyPriorityQueue queue;
        add(queue, make(Priority::Low, "a"));
        add(queue, make(Priority::Low, "b"));
        queue.extractNext();
        queue.extractNext();
        const Emergency third = add(queue, make(Priority::Low, "c"));
        record("R08 sequence never reused", "insert 2, extract 2, insert 1",
               "sequence=3, id=" + makeEmergencyId(3),
               "sequence=" + std::to_string(third.sequence) + ", id=" + third.id);
    }
    {   // R09 (review finding F1)
        EmergencyPriorityQueue queue;
        const bool accepted = queue.insert(make(static_cast<Priority>(99), "bogus")).has_value();
        const Emergency next = add(queue, make(Priority::Low, "ok"));
        record("R09 invalid priority rejected (F1)", "insert priority value 99, then a valid Low",
               "accepted=false, size=1, next sequence=1",
               "accepted=" + yesNo(accepted) + ", size=" + std::to_string(queue.size()) +
                   ", next sequence=" + std::to_string(next.sequence));
    }
    {   // R10 (review finding F1)
        EmergencyPriorityQueue queue;
        add(queue, make(Priority::High, "genuine High"));
        const bool accepted = queue.insert(make(static_cast<Priority>(99), "bogus")).has_value();
        record("R10 invalid priority cannot outrank High (F1)",
               "insert High, then priority value 99",
               "accepted=false, first served=genuine High",
               "accepted=" + yesNo(accepted) + ", first served=" + queue.extractNext()->description);
    }
    {   // R11 (review finding F4)
        EmergencyPriorityQueue queue;
        Emergency completed = make(Priority::Low, "x");
        completed.status = EmergencyStatus::Completed;
        const Emergency stored = add(queue, completed);
        record("R11 insert forces status Pending", "insert emergency pre-set to Completed",
               "Pending", statusToString(stored.status));
    }
    {   // R12
        EmergencyPriorityQueue queue;
        add(queue, make(Priority::Low, "low"));
        add(queue, make(Priority::High, "high"));
        add(queue, make(Priority::Medium, "medium"));
        std::string order;
        for (const Emergency& item : queue.snapshotInOrder()) {
            if (!order.empty()) order += ",";
            order += item.description;
        }
        record("R12 snapshot order, queue unchanged", "insert Low, High, Medium; snapshot",
               "high,medium,low; size still 3",
               order + "; size still " + std::to_string(queue.size()));
    }
    {   // R13
        const unsigned int seed = 12345;
        const int operationCount = 300;
        std::mt19937 generator(seed);
        const Priority choices[] = {Priority::Low, Priority::Medium, Priority::High};
        EmergencyPriorityQueue queue;
        std::vector<Emergency> inserted;
        bool alwaysValid = true;
        for (int count = 0; count < operationCount; ++count) {
            inserted.push_back(add(queue, make(choices[generator() % 3], std::to_string(count))));
            alwaysValid = alwaysValid && queue.isValidHeap();
        }
        std::sort(inserted.begin(), inserted.end(), comesBefore);  // reference order
        bool sameOrder = true;
        for (const Emergency& expected : inserted) {
            sameOrder = sameOrder && (queue.extractNext()->sequence == expected.sequence);
            alwaysValid = alwaysValid && queue.isValidHeap();
        }
        record("R13 randomised heap check", "300 random priorities (seed 12345), extract all",
               "heap rule held after every operation=true, order matches reference=true",
               "heap rule held after every operation=" + yesNo(alwaysValid) +
                   ", order matches reference=" + yesNo(sameOrder));
    }
    {   // R14
        Priority parsed = Priority::Low;
        const bool okHigh = priorityFromString("hIgH", parsed);
        const std::string first = okHigh ? priorityToString(parsed) : "rejected";
        parsed = Priority::Medium;
        const bool okUrgent = priorityFromString("urgent", parsed);
        const bool okEmpty = priorityFromString("", parsed);
        record("R14 priority text parsing", "\"hIgH\", \"urgent\", \"\"",
               "High, rejected, rejected (output left unchanged=Medium)",
               first + ", " + (okUrgent ? "accepted" : "rejected") + ", " +
                   (okEmpty ? "accepted" : "rejected") +
                   " (output left unchanged=" + priorityToString(parsed) + ")");
    }
    {   // R15 (review finding F2)
        record("R15 emergency id format (F2)", "sequence 7, 12345, 0, -1",
               "EM-0007, EM-12345, empty, empty",
               makeEmergencyId(7) + ", " + makeEmergencyId(12345) + ", " +
                   (makeEmergencyId(0).empty() ? "empty" : makeEmergencyId(0)) + ", " +
                   (makeEmergencyId(-1).empty() ? "empty" : makeEmergencyId(-1)));
    }
    {   // R16 (review finding F4)
        Emergency high = make(Priority::High, "h");     high.sequence = 1;
        Emergency medium = make(Priority::Medium, "m"); medium.sequence = 2;
        Emergency low = make(Priority::Low, "l");       low.sequence = 3;
        Emergency firstHigh = make(Priority::High, "fh");   firstHigh.sequence = 4;
        Emergency secondHigh = make(Priority::High, "sh");  secondHigh.sequence = 5;
        using Items = std::vector<Emergency>;
        const std::string actual =
            "valid arrays: " +
            yesNo(EmergencyPriorityQueue::satisfiesHeapRule(Items{})) + "," +
            yesNo(EmergencyPriorityQueue::satisfiesHeapRule(Items{low})) + "," +
            yesNo(EmergencyPriorityQueue::satisfiesHeapRule(Items{high, low, medium})) +
            "; broken arrays: " +
            yesNo(EmergencyPriorityQueue::satisfiesHeapRule(Items{low, high})) + "," +
            yesNo(EmergencyPriorityQueue::satisfiesHeapRule(Items{medium, low, high})) + "," +
            yesNo(EmergencyPriorityQueue::satisfiesHeapRule(Items{secondHigh, firstHigh}));
        record("R16 heap-rule checker can say false (F4)",
               "[], [Low], [High,Low,Med]; [Low,High], [Med,Low,High], [High#5,High#4]",
               "valid arrays: true,true,true; broken arrays: false,false,false", actual);
    }

    std::cout << "\nReport rows: " << (passedRows + failedRows) << ", passed: " << passedRows
              << ", failed: " << failedRows << "\n";
    return failedRows == 0 ? 0 : 1;
}
