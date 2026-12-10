# ResQ DSA Core: Review and Test Report

**Scope: sections 1-7 describe the Stage 1 review (Emergency record + custom binary min-heap). Section 8 is the update after the graph, Dijkstra, ambulance/hospital records and DispatchManager were implemented and tested.**

## 1. Environment (where the tests were actually run)

```
OS:       Linux 6.18.44-fc-v653
Compiler: g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0
Flags:    -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion -Wshadow -Wold-style-cast
Not run:  CMake build (cmake is not installed in the review sandbox); MSVC; MinGW on Windows
```

## 2. Unit-test suite (resq_tests), actual output

```
=== ResQ unit tests ===
[ PASS ] higherPriorityComesBeforeLowerPriority
[ PASS ] equalPriorityEarlierSequenceComesFirst
[ PASS ] anEmergencyDoesNotComeBeforeItself
[ PASS ] priorityTextRoundTrip
[ PASS ] priorityParsingIgnoresCaseAndRejectsUnknownText
[ PASS ] statusTextIsReadable
[ PASS ] emergencyIdIsBuiltFromSequence
[ PASS ] noEmergencyIdExistsForSequenceNumbersThatWereNeverIssued
[ PASS ] onlyLowMediumAndHighAreValidPriorities
[ PASS ] newQueueIsEmpty
[ PASS ] insertAssignsIncreasingSequenceNumbersAndPendingStatus
[ PASS ] peekReturnsNextEmergencyWithoutRemovingIt
[ PASS ] extractionOrderFollowsPriority
[ PASS ] equalPriorityIsServedFirstInFirstOut
[ PASS ] blueprintTraceIsServedInTheDocumentedOrder
[ PASS ] lateHighPriorityOvertakesWaitingLowPriority
[ PASS ] insertAndExtractCanBeInterleaved
[ PASS ] sequenceNumbersAreNeverReusedAfterExtraction
[ PASS ] snapshotListsServiceOrderAndLeavesQueueUnchanged
[ PASS ] heapRuleHoldsAfterEveryOperationAndMatchesSortedOrder
[ PASS ] insertRejectsInvalidPriorityAndLeavesQueueUntouched
[ PASS ] invalidPriorityCanNeverOutrankGenuineHighPriority
[ PASS ] insertForcesStatusPendingEvenIfCallerSetSomethingElse
[ PASS ] heapRuleCheckerAcceptsValidAndRejectsBrokenArrays
[ PASS ] checkEqEvaluatesEachArgumentExactlyOnceEvenWhenItFails
[ PASS ] checkEqPassesForEqualValuesAndEvaluatesOnce

26 tests, 1733 checks, 0 failed checks.
ALL TESTS PASSED
```

Same suite rebuilt with AddressSanitizer + UndefinedBehaviorSanitizer (no memory errors or undefined behaviour reported):

```

26 tests, 1733 checks, 0 failed checks.
ALL TESTS PASSED
```

## 3. Scenario report (inputs, expected and actual values)

The Actual column is printed by the code under test (tests/report/dsa_report.cpp).

| Test name | Input | Expected | Actual | Result |
|---|---|---|---|---|
| R01 empty queue | new queue, then peek and extract | empty=true, size=0, peek=none, extract=none | empty=true, size=0, peek=none, extract=none | PASS |
| R02 priority order | insert Low, Medium, High; extract all | high,medium,low | high,medium,low | PASS |
| R03 equal-priority FIFO | insert High A,B,C,D,E; extract all | A,B,C,D,E | A,B,C,D,E | PASS |
| R04 blueprint trace | arrivals E1 Low, E2 High, E3 Medium, E4 High, E5 Low | E2,E4,E3,E1,E5 | E2,E4,E3,E1,E5 | PASS |
| R05 late High overtakes Low | Low, Low, then High arrives | latecomer,waiting1,waiting2 | latecomer,waiting1,waiting2 | PASS |
| R06 peek does not remove | insert Low, High; peek twice | peek=high/high, size 2->2 | peek=high/high, size 2->2 | PASS |
| R07 interleaved insert/extract | ins Low first; ext; ins Med m1, Low l1; ext; ins High h1, Med m2; ext all | first;m1;h1,m2,l1 | first;m1;h1,m2,l1 | PASS |
| R08 sequence never reused | insert 2, extract 2, insert 1 | sequence=3, id=EM-0003 | sequence=3, id=EM-0003 | PASS |
| R09 invalid priority rejected (F1) | insert priority value 99, then a valid Low | accepted=false, size=1, next sequence=1 | accepted=false, size=1, next sequence=1 | PASS |
| R10 invalid priority cannot outrank High (F1) | insert High, then priority value 99 | accepted=false, first served=genuine High | accepted=false, first served=genuine High | PASS |
| R11 insert forces status Pending | insert emergency pre-set to Completed | Pending | Pending | PASS |
| R12 snapshot order, queue unchanged | insert Low, High, Medium; snapshot | high,medium,low; size still 3 | high,medium,low; size still 3 | PASS |
| R13 randomised heap check | 300 random priorities (seed 12345), extract all | heap rule held after every operation=true, order matches reference=true | heap rule held after every operation=true, order matches reference=true | PASS |
| R14 priority text parsing | "hIgH", "urgent", "" | High, rejected, rejected (output left unchanged=Medium) | High, rejected, rejected (output left unchanged=Medium) | PASS |
| R15 emergency id format (F2) | sequence 7, 12345, 0, -1 | EM-0007, EM-12345, empty, empty | EM-0007, EM-12345, empty, empty | PASS |
| R16 heap-rule checker can say false (F4) | [], [Low], [High,Low,Med]; [Low,High], [Med,Low,High], [High#5,High#4] | valid arrays: true,true,true; broken arrays: false,false,false | valid arrays: true,true,true; broken arrays: false,false,false | PASS |

Report rows: 16, passed: 16, failed: 0

## 4. Mutation check: can the tests actually fail?

Each row injects ONE deliberate bug into a copy of the code (tests/tools/mutation_check.sh). A mutant is KILLED when the suite fails.

**Before the review fixes** (16 mutants):

| Mutant | Injected bug | Result |
|---|---|---|
| M01 | FIFO tie-break reversed (later arrival first) | KILLED by the tests |
| M02 | priority comparison reversed (Low before High) | KILLED by the tests |
| M03 | heapify-up never swaps | KILLED by the tests |
| M04 | heapify-down ignores the right child | KILLED by the tests |
| M05 | heapify-down ignores the left child | KILLED by the tests |
| M06 | wrong parent index formula | KILLED by the tests |
| M07 | extractNext never repairs the heap | KILLED by the tests |
| M08 | insert never repairs the heap | KILLED by the tests |
| M09 | sequence counter never advances | KILLED by the tests |
| M10 | peek returns the last element, not the root | KILLED by the tests |
| M11 | isValidHeap always says true | **SURVIVED** (test gap) |
| M12 | wrong right-child index | KILLED by the tests |
| M13 | wrong left-child index | KILLED by the tests |
| M14 | insert no longer forces status Pending | **SURVIVED** (test gap) |
| M15 | insert no longer sets the id | KILLED by the tests |
| M16 | priority parsing becomes case-sensitive | KILLED by the tests |

Mutants killed: 14, survived: 2, invalid: 0

**After the review fixes** (18 mutants):

| Mutant | Injected bug | Result |
|---|---|---|
| M01 | FIFO tie-break reversed (later arrival first) | KILLED by the tests |
| M02 | priority comparison reversed (Low before High) | KILLED by the tests |
| M03 | heapify-up never swaps | KILLED by the tests |
| M04 | heapify-down ignores the right child | KILLED by the tests |
| M05 | heapify-down ignores the left child | KILLED by the tests |
| M06 | wrong parent index formula | KILLED by the tests |
| M07 | extractNext never repairs the heap | KILLED by the tests |
| M08 | insert never repairs the heap | KILLED by the tests |
| M09 | sequence counter never advances | KILLED by the tests |
| M10 | peek returns the last element, not the root | KILLED by the tests |
| M11 | isValidHeap always says true | KILLED by the tests |
| M12 | wrong right-child index | KILLED by the tests |
| M13 | wrong left-child index | KILLED by the tests |
| M14 | insert no longer forces status Pending | KILLED by the tests |
| M15 | insert no longer sets the id | KILLED by the tests |
| M16 | priority parsing becomes case-sensitive | KILLED by the tests |
| M17 | insert accepts invalid priority values | KILLED by the tests |
| M18 | makeEmergencyId accepts sequence numbers that were never issued | KILLED by the tests |

Mutants killed: 18, survived: 0, invalid: 0

## 5. Review findings (all fixed, each with a regression test)

| ID | Problem | Cause | Fix | Regression tests |
|---|---|---|---|---|
| F1 | An out-of-range priority (e.g. `static_cast<Priority>(99)`) was accepted by `insert` and was then served **before every genuine High** emergency. Probe output before the fix: `first served: bogus priority 99`. | `comesBefore` compares the raw integer values and `insert` never checked that the value is one of Low/Medium/High. | New `isValidPriority()`; `insert` returns `std::nullopt` for invalid values, changes nothing and uses no sequence number; `insert` is `[[nodiscard]]` so a rejection cannot be ignored silently. | `insertRejectsInvalidPriorityAndLeavesQueueUntouched`, `invalidPriorityCanNeverOutrankGenuineHighPriority`, `onlyLowMediumAndHighAreValidPriorities`; mutant M17 |
| F2 | `makeEmergencyId(-1)` returned the malformed `EM-00-1`; `makeEmergencyId(0)` returned `EM-0000` for something never queued. | No check that the sequence number was ever issued. | Returns an empty string for `sequence < kFirstSequenceNumber`; the constant now lives in one place (`Emergency.h`). | `noEmergencyIdExistsForSequenceNumbersThatWereNeverIssued`; mutant M18 |
| F3 | Test-helper defect: `CHECK_EQ` pasted its arguments twice, so on failure `CHECK_EQ(queue.extractNext()->x, ...)` extracted a second element just to print the message. Before the fix the self-test reported `evaluationCount: actual 2, wanted 1`. | Macro text substitution. | `CHECK_EQ` now calls a function template, so each argument is evaluated once. | `checkEqEvaluatesEachArgumentExactlyOnceEvenWhenItFails` |
| F4 | Two test gaps found by mutation testing: M11 (`isValidHeap` always true) and M14 (status never forced to Pending) both **survived** the original suite. | The tests never proved `isValidHeap` can return false, and Pending is also the default value, hiding a missing assignment. | `satisfiesHeapRule(array)` is static so tests can feed it broken arrays; a test inserts an emergency pre-set to Completed. | `heapRuleCheckerAcceptsValidAndRejectsBrokenArrays`, `insertForcesStatusPendingEvenIfCallerSetSomethingElse` |

**Inspected, no defect found:**
- `heapifyUp` / `heapifyDown`: correct (every one of the 14 mutants aimed at them was killed; randomised test checks the heap rule after every operation against a reference order).
- `extractNext` with a single element does a harmless self copy-assignment; ASan/UBSan are clean.
- `parentIndex(0)` would underflow, but it is private and every caller checks `index > 0`; this precondition is now documented in the header.
- Not validated here by design: an empty `locationId` or an id that is not in the graph. The queue does not know the graph; the dispatch layer (later stage) must check it.
- `int` sequence counter would overflow after about 2 billion emergencies: not a realistic risk for this simulation.

## 6. Requested checks (status when Stage 1 was reviewed; superseded by section 8)

| # | Check | Status |
|---|---|---|
| 1-4 | Heap, heapify-up/down, priority order, FIFO | **Reviewed and tested** (sections 2-5) |
| 5 | Adjacency list stores roads correctly | NOT IMPLEMENTED, no tests |
| 6 | Invalid edges / negative distances rejected | NOT IMPLEMENTED, no tests |
| 7-9 | Dijkstra distances, route vs distance, disconnected vertices | NOT IMPLEMENTED, no tests |
| 10-13 | Busy / unreachable exclusion, best ambulance, no ambulance available | NOT IMPLEMENTED, no tests |
| 14 | Edge cases / invalid input | Done for Stage 1 only |
| 15 | Memory safety / lifetimes | Stage 1 checked with ASan + UBSan; value types only (`vector`, `string`, `optional`), no raw owning pointers |

## 7. Complexity of the implemented operations (n = waiting emergencies)

| Operation | Time | Extra space | Why |
|---|---|---|---|
| `insert` | O(log n) | O(1) amortised | one append + at most one swap per tree level |
| `peek` | O(1) | O(1) | root is index 0 |
| `extractNext` | O(log n) | O(1) | move last to root + heapify-down |
| `empty`, `size` | O(1) | O(1) | vector size |
| `isValidHeap`, `satisfiesHeapRule` | O(n) | O(1) | one pass over all elements |
| `snapshotInOrder` | O(n log n) | O(n) | copies the queue, then extracts every element |
| Whole queue | | O(n) | one `vector<Emergency>` |

## 8. Update: graph, Dijkstra, ambulances/hospitals and dispatch logic (implemented and tested)

Environment: Linux 6.18.44-fc-v726, g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0. Flags: -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wsign-conversion -Wshadow -Wold-style-cast.

| Requested check | Covered by (tests that were executed) |
|---|---|
| 5 Adjacency list stores roads correctly | addRoadStoresTheRoadInBothDirections, addVertexStoresIdAndName |
| 6 Invalid edges and negative distances rejected | addRoadRejectsInvalidDistances (0, negative, NaN, +/-infinity), addRoadRejectsSelfLoops, addRoadRejectsUnknownLocations, addRoadRejectsDuplicateRoadsInEitherOrder, addVertexRejectsEmptyAndDuplicateValues |
| 7 Dijkstra distances correct | shortestPathPrefersTheIndirectShorterRoute, shortestPathWorksInBothDirections, longChainIsHandled, dijkstraAgreesWithFloydWarshallOnRandomGraphs (40 random graphs, every vertex pair, against an independent algorithm) |
| 8 Route matches distance | routeReconstructionMatchesTheDistance and the random test (sum of road lengths along the returned path equals the distance) |
| 9 Disconnected locations | isolatedVertexIsAllowedAndUnreachable, disconnectedDestinationIsUnreachable, isolatedVertexToItselfIsStillReachable |
| 10 Busy ambulances excluded | recommendExcludesBusyAmbulancesAndTiesGoToTheLowestId, confirmRejectsABusyAmbulanceAndChangesNothing |
| 11 Unreachable ambulances excluded | recommendExcludesUnreachableAmbulances, confirmRejectsAnUnreachableAmbulanceAndChangesNothing |
| 12 Best ambulance selected | recommendPicksTheShortestValidDistance, tie rule (lowest id), aReleasedAmbulanceCanBeAssignedAgain |
| 13 No ambulance available | recommendHandlesNoAmbulanceAvailable, recommendHandlesNoAmbulanceThatCanReachTheIncident, recommendWorksWithNoAmbulancesAtAll |
| 14 Edge cases / invalid input | source = destination, invalid vertex indexes, empty graph, invalid priority/description/location, invalid status transitions, import of inconsistent saved state |
| 15 Memory / lifetimes | whole suite run under AddressSanitizer + UndefinedBehaviorSanitizer (below); only value types, no raw owning pointers |

### Unit suite output (strict build)

```
=== ResQ unit tests ===
[ PASS ] higherPriorityComesBeforeLowerPriority
[ PASS ] equalPriorityEarlierSequenceComesFirst
[ PASS ] anEmergencyDoesNotComeBeforeItself
[ PASS ] priorityTextRoundTrip
[ PASS ] priorityParsingIgnoresCaseAndRejectsUnknownText
[ PASS ] statusTextIsReadable
[ PASS ] emergencyIdIsBuiltFromSequence
[ PASS ] noEmergencyIdExistsForSequenceNumbersThatWereNeverIssued
[ PASS ] onlyLowMediumAndHighAreValidPriorities
[ PASS ] newQueueIsEmpty
[ PASS ] insertAssignsIncreasingSequenceNumbersAndPendingStatus
[ PASS ] peekReturnsNextEmergencyWithoutRemovingIt
[ PASS ] extractionOrderFollowsPriority
[ PASS ] equalPriorityIsServedFirstInFirstOut
[ PASS ] blueprintTraceIsServedInTheDocumentedOrder
[ PASS ] lateHighPriorityOvertakesWaitingLowPriority
[ PASS ] insertAndExtractCanBeInterleaved
[ PASS ] sequenceNumbersAreNeverReusedAfterExtraction
[ PASS ] snapshotListsServiceOrderAndLeavesQueueUnchanged
[ PASS ] heapRuleHoldsAfterEveryOperationAndMatchesSortedOrder
[ PASS ] insertRejectsInvalidPriorityAndLeavesQueueUntouched
[ PASS ] invalidPriorityCanNeverOutrankGenuineHighPriority
[ PASS ] insertForcesStatusPendingEvenIfCallerSetSomethingElse
[ PASS ] heapRuleCheckerAcceptsValidAndRejectsBrokenArrays
[ PASS ] checkEqEvaluatesEachArgumentExactlyOnceEvenWhenItFails
[ PASS ] checkEqPassesForEqualValuesAndEvaluatesOnce
[ PASS ] addVertexStoresIdAndName
[ PASS ] addVertexRejectsEmptyAndDuplicateValues
[ PASS ] addRoadStoresTheRoadInBothDirections
[ PASS ] addRoadRejectsUnknownLocations
[ PASS ] addRoadRejectsSelfLoops
[ PASS ] addRoadRejectsInvalidDistances
[ PASS ] addRoadRejectsDuplicateRoadsInEitherOrder
[ PASS ] invalidIndexesAreCheckedNotUndefined
[ PASS ] isolatedVertexIsAllowedAndUnreachable
[ PASS ] connectedGraphIsDetectedAndEmptyGraphIsConnected
[ PASS ] reachableFromUnknownSourceReachesNothing
[ PASS ] shortestPathPrefersTheIndirectShorterRoute
[ PASS ] routeReconstructionMatchesTheDistance
[ PASS ] shortestPathWorksInBothDirections
[ PASS ] sourceEqualToDestinationGivesZeroDistance
[ PASS ] disconnectedDestinationIsUnreachable
[ PASS ] isolatedVertexToItselfIsStillReachable
[ PASS ] invalidVertexIndexesAreReportedUnreachable
[ PASS ] equalLengthAlternativesGiveTheSameDistance
[ PASS ] longChainIsHandled
[ PASS ] dijkstraAgreesWithFloydWarshallOnRandomGraphs
[ PASS ] initializeRejectsInvalidConfiguration
[ PASS ] registerRejectsUnknownLocationInvalidPriorityAndBadDescription
[ PASS ] registerAcceptsLongestDescriptionAndTrimsSpaces
[ PASS ] registeredEmergencyIsPendingAndQueued
[ PASS ] higherPriorityIsNextAndEqualPriorityIsFifo
[ PASS ] recommendPicksTheShortestValidDistance
[ PASS ] recommendWithoutIdUsesTheNextEmergency
[ PASS ] recommendExcludesUnreachableAmbulances
[ PASS ] recommendExcludesBusyAmbulancesAndTiesGoToTheLowestId
[ PASS ] recommendHandlesNoAmbulanceAvailable
[ PASS ] recommendHandlesNoAmbulanceThatCanReachTheIncident
[ PASS ] recommendWorksWithNoAmbulancesAtAll
[ PASS ] ambulanceAlreadyAtTheIncidentHasDistanceZero
[ PASS ] recommendRefusesInvalidRequests
[ PASS ] recommendDoesNotChangeAnyState
[ PASS ] confirmAssignsTheAmbulanceAndAdvancesTheQueue
[ PASS ] confirmRejectsABusyAmbulanceAndChangesNothing
[ PASS ] confirmRejectsADuplicateAssignment
[ PASS ] confirmRejectsAnUnreachableAmbulanceAndChangesNothing
[ PASS ] confirmRejectsUnknownRecordsAndOutOfOrderEmergencies
[ PASS ] hospitalOptionsAreSortedAndUnreachableOnesComeLast
[ PASS ] selectHospitalValidatesEverything
[ PASS ] fullLifecycleReleasesTheAmbulance
[ PASS ] invalidStatusTransitionsAreRefused
[ PASS ] aReleasedAmbulanceCanBeAssignedAgain
[ PASS ] findRouteReturnsDistanceRouteAndHandlesBadInput
[ PASS ] statsCountEmergenciesAndAmbulances
[ PASS ] exportAndImportRestoreEverythingIncludingQueueOrder
[ PASS ] sequenceCounterSurvivesWhenEveryEmergencyHasLeftTheQueue
[ PASS ] importRejectsInconsistentStateAndChangesNothing
[ PASS ] resetClearsEverything

78 tests, 13829 checks, 0 failed checks.
ALL TESTS PASSED
```

### AddressSanitizer + UBSan run of the same suite

```

78 tests, 13829 checks, 0 failed checks.
ALL TESTS PASSED
```

### Mutation check on the final code (18 injected bugs)

| Mutant | Injected bug | Result |
|---|---|---|
tests/tools/mutation_check.sh: line 44:   645 Segmentation fault      timeout 20 "$WORK/p/mutant" > /dev/null 2>&1
| M01 | FIFO tie-break reversed (later arrival first) | KILLED by the tests |
| M02 | priority comparison reversed (Low before High) | KILLED by the tests |
| M03 | heapify-up never swaps | KILLED by the tests |
| M04 | heapify-down ignores the right child | KILLED by the tests |
| M05 | heapify-down ignores the left child | KILLED by the tests |
| M06 | wrong parent index formula | KILLED by the tests |
| M07 | extractNext never repairs the heap | KILLED by the tests |
| M08 | insert never repairs the heap | KILLED by the tests |
tests/tools/mutation_check.sh: line 44:   981 Segmentation fault      timeout 20 "$WORK/p/mutant" > /dev/null 2>&1
| M09 | sequence counter never advances | KILLED by the tests |
tests/tools/mutation_check.sh: line 44:  1023 Segmentation fault      timeout 20 "$WORK/p/mutant" > /dev/null 2>&1
| M10 | peek returns the last element, not the root | KILLED by the tests |
| M11 | isValidHeap always says true | KILLED by the tests |
| M12 | wrong right-child index | KILLED by the tests |
| M13 | wrong left-child index | KILLED by the tests |
| M14 | insert no longer forces status Pending | KILLED by the tests |
tests/tools/mutation_check.sh: line 44:  1233 Segmentation fault      timeout 20 "$WORK/p/mutant" > /dev/null 2>&1
| M15 | insert no longer sets the id | KILLED by the tests |
| M16 | priority parsing becomes case-sensitive | KILLED by the tests |
| M17 | insert accepts invalid priority values | KILLED by the tests |
| M18 | makeEmergencyId accepts sequence numbers that were never issued | KILLED by the tests |

Mutants killed: 18, survived: 0, invalid: 0

(A mutant that crashes the test program counts as killed.)

### NOT verified in this report

- The HTTP backend (ApiServer, StaticDataLoader, StateStore, Application, main) and the API integration tests need cpp-httplib and nlohmann/json, which were not available. They were only type-checked against hand-written stand-ins of those two APIs (`-fsyntax-only`), which is NOT a test: nothing was linked or run.
- CMake configuration, MinGW/MSVC builds on Windows.
