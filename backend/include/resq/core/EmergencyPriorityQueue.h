// EmergencyPriorityQueue.h
// ---------------------------------------------------------------------------
// A hand-written BINARY MIN-HEAP that serves emergencies in the right order.
//
// "Min" here means "comes out first": the root of the heap is always the
// emergency that must be served next (highest priority, and among equal
// priorities the one that arrived first). The ordering itself lives in
// resq::comesBefore() (see Emergency.h).
//
// We do NOT use std::priority_queue. The heap is stored in a std::vector
// (a dynamic array) and we write the sift-up / sift-down logic ourselves.
//
// Array layout of a heap with n elements (index 0 is the root):
//
//   level 0:                 [0]
//   level 1:        [1]               [2]
//   level 2:    [3]     [4]       [5]     [6]
//
//   [0] is the parent of [1] and [2]; [1] is the parent of [3] and [4];
//   [2] is the parent of [5] and [6]. The tree is filled level by level,
//   left to right, so it fits in an array with no gaps.
//
//   parent of i      = (i - 1) / 2
//   left child of i  = 2 * i + 1
//   right child of i = 2 * i + 2
//
// HEAP RULE (invariant): no element comes before its parent.
//
// Complexity (n = number of waiting emergencies):
//   insert        O(log n)      peek   O(1)
//   extractNext   O(log n)      empty / size  O(1)
//   Space         O(n)
// ---------------------------------------------------------------------------
#ifndef RESQ_CORE_EMERGENCY_PRIORITY_QUEUE_H
#define RESQ_CORE_EMERGENCY_PRIORITY_QUEUE_H

#include <cstddef>
#include <optional>
#include <vector>

#include "resq/domain/Emergency.h"

namespace resq {

class EmergencyPriorityQueue {
public:
    EmergencyPriorityQueue();

    // Adds an emergency to the queue.
    //  - rejects an invalid priority value (returns std::nullopt, changes
    //    nothing and does NOT use up a sequence number),
    //  - otherwise gives it the next sequence number (1, 2, 3, ...) and a
    //    matching id, sets its status to Pending, and restores the heap rule
    //    using heapify-up.
    // Returns the stored emergency (sequence and id filled in).
    // [[nodiscard]]: ignoring the result could silently drop an emergency.
    [[nodiscard]] std::optional<Emergency> insert(Emergency emergency);

    // Re-inserts an emergency that was SAVED earlier, keeping its original
    // sequence number and id (used when the server restarts). Rules: priority
    // must be valid and sequence >= kFirstSequenceNumber; status is forced to
    // Pending; the caller guarantees sequence numbers are unique. Returns false
    // (and changes nothing) if the emergency is not acceptable.
    [[nodiscard]] bool insertRestored(const Emergency& emergency);

    // The sequence number the next insert() will receive.
    int nextSequence() const;

    // Makes sure the counter is at least `value` (never moves it backwards), so
    // a restart can not reuse the numbers of emergencies that already left the queue.
    void advanceNextSequenceTo(int value);

    // Returns the emergency that would be served next WITHOUT removing it.
    // Returns std::nullopt when the queue is empty.
    std::optional<Emergency> peek() const;

    // Removes and returns the emergency that must be served next.
    // Returns std::nullopt when the queue is empty.
    std::optional<Emergency> extractNext();

    bool empty() const;
    std::size_t size() const;

    // Copy of all waiting emergencies in service order. The queue itself is
    // not changed. Costs O(n log n); meant for displaying the queue.
    std::vector<Emergency> snapshotInOrder() const;

    // Checks the heap rule on this queue. O(n).
    bool isValidHeap() const;

    // Checks the heap rule on ANY array: no element may come before its
    // parent. It is static and public so the tests can hand it a deliberately
    // broken array and prove the checker really can say "false".
    static bool satisfiesHeapRule(const std::vector<Emergency>& items);

private:
    // Index helpers (see the diagram above). parentIndex requires index > 0
    // (the root has no parent); every caller checks this first.
    static std::size_t parentIndex(std::size_t index);
    static std::size_t leftChildIndex(std::size_t index);
    static std::size_t rightChildIndex(std::size_t index);

    // Moves the element at `index` UP until its parent no longer comes after it.
    void heapifyUp(std::size_t index);
    // Moves the element at `index` DOWN until neither child comes before it.
    void heapifyDown(std::size_t index);

    std::vector<Emergency> heap_;  // the heap, stored as an array
    int nextSequence_;             // sequence number given to the next insert
};

}  // namespace resq

#endif  // RESQ_CORE_EMERGENCY_PRIORITY_QUEUE_H
