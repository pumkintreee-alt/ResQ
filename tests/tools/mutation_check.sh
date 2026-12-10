#!/usr/bin/env bash
# mutation_check.sh
# ---------------------------------------------------------------------------
# Purpose: prove that the unit tests can actually FAIL.
# For each "mutant" we copy the project, inject ONE deliberate bug with sed,
# build it and run the tests. A good test suite must report FAILURE for every
# mutant ("KILLED"). A mutant that still passes ("SURVIVED") means a test gap.
#
# Usage (from the ResQ folder, in a bash shell such as MSYS2 or Git Bash):
#     bash tests/tools/mutation_check.sh
# Prints a Markdown table.
# ---------------------------------------------------------------------------
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d)"
SOURCES="backend/src/domain/Emergency.cpp backend/src/domain/Ambulance.cpp backend/src/core/EmergencyPriorityQueue.cpp backend/src/core/Graph.cpp backend/src/core/Dijkstra.cpp backend/src/services/DispatchManager.cpp"
TESTS="tests/unit/test_main.cpp tests/unit/test_emergency.cpp tests/unit/test_emergency_priority_queue.cpp tests/unit/test_helper_selftest.cpp tests/unit/test_graph.cpp tests/unit/test_dijkstra.cpp tests/unit/test_dispatch_manager.cpp"

# id | file | sed expression | human description
MUTANTS=(
"M01|backend/src/domain/Emergency.cpp|s|return a.sequence < b.sequence;|return a.sequence > b.sequence;|FIFO tie-break reversed (later arrival first)"
"M02|backend/src/domain/Emergency.cpp|s|static_cast<int>(a.priority) > static_cast<int>(b.priority)|static_cast<int>(a.priority) < static_cast<int>(b.priority)|priority comparison reversed (Low before High)"
"M03|backend/src/core/EmergencyPriorityQueue.cpp|s|if (!comesBefore(heap_\\[index\\], heap_\\[parent\\])) {|if (true) {|heapify-up never swaps"
"M04|backend/src/core/EmergencyPriorityQueue.cpp|s|if (right < count \\&\\& comesBefore|if (false \\&\\& right < count \\&\\& comesBefore|heapify-down ignores the right child"
"M05|backend/src/core/EmergencyPriorityQueue.cpp|s|if (left < count \\&\\& comesBefore|if (false \\&\\& left < count \\&\\& comesBefore|heapify-down ignores the left child"
"M06|backend/src/core/EmergencyPriorityQueue.cpp|s|return (index - 1) / 2;|return index / 2;|wrong parent index formula"
"M07|backend/src/core/EmergencyPriorityQueue.cpp|s|heapifyDown(0);|;|extractNext never repairs the heap"
"M08|backend/src/core/EmergencyPriorityQueue.cpp|s|heapifyUp(heap_.size() - 1);|;|insert never repairs the heap"
"M09|backend/src/core/EmergencyPriorityQueue.cpp|s|++nextSequence_;|;|sequence counter never advances"
"M10|backend/src/core/EmergencyPriorityQueue.cpp|s|return heap_.front();  // the root|return heap_.back();  // the root|peek returns the last element, not the root"
"M11|backend/src/core/EmergencyPriorityQueue.cpp|s|if (comesBefore(items\\[index\\], items\\[parentIndex(index)\\])) {|if (false) {|isValidHeap always says true"
"M12|backend/src/core/EmergencyPriorityQueue.cpp|s|return 2 \\* index + 2;|return 2 * index + 3;|wrong right-child index"
"M13|backend/src/core/EmergencyPriorityQueue.cpp|s|return 2 \\* index + 1;|return 2 * index + 2;|wrong left-child index"
"M14|backend/src/core/EmergencyPriorityQueue.cpp|s|emergency.status = EmergencyStatus::Pending;|;|insert no longer forces status Pending"
"M15|backend/src/core/EmergencyPriorityQueue.cpp|s|emergency.id = makeEmergencyId(nextSequence_);|;|insert no longer sets the id"
"M16|backend/src/domain/Emergency.cpp|s|const std::string wanted = toLowerCase(text);|const std::string wanted = text;|priority parsing becomes case-sensitive"
"M17|backend/src/core/EmergencyPriorityQueue.cpp|s|if (!isValidPriority(emergency.priority)) {|if (false) {|insert accepts invalid priority values"
"M18|backend/src/domain/Emergency.cpp|s|if (sequence < kFirstSequenceNumber) {|if (false) {|makeEmergencyId accepts sequence numbers that were never issued"
)

echo "| Mutant | Injected bug | Result |"
echo "|---|---|---|"
killed=0; survived=0; invalid=0
for entry in "${MUTANTS[@]}"; do
    # Entry layout: id | file | s | text to find | replacement | description
    IFS='|' read -r id file _ find replace description <<< "$entry"
    expr="s|${find}|${replace}|"
    rm -rf "$WORK/p"; mkdir -p "$WORK/p"
    cp -r "$ROOT/backend" "$ROOT/tests" "$WORK/p/"
    before="$(md5sum "$WORK/p/$file" | cut -d' ' -f1)"
    sed -i "$expr" "$WORK/p/$file"
    after="$(md5sum "$WORK/p/$file" | cut -d' ' -f1)"
    if [ "$before" = "$after" ]; then
        echo "| $id | $description | INVALID (pattern did not match) |"; invalid=$((invalid+1)); continue
    fi
    ( cd "$WORK/p" && g++ -std=c++17 -Ibackend/include -Itests $SOURCES $TESTS -o mutant 2>/dev/null )
    if [ ! -x "$WORK/p/mutant" ]; then
        echo "| $id | $description | INVALID (did not compile) |"; invalid=$((invalid+1)); continue
    fi
    if timeout 20 "$WORK/p/mutant" >/dev/null 2>&1; then
        echo "| $id | $description | **SURVIVED** (test gap) |"; survived=$((survived+1))
    else
        echo "| $id | $description | KILLED by the tests |"; killed=$((killed+1))
    fi
done
echo ""
echo "Mutants killed: $killed, survived: $survived, invalid: $invalid"
rm -rf "$WORK"
