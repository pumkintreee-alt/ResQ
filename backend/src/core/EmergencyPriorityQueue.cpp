// EmergencyPriorityQueue.cpp
#include "resq/core/EmergencyPriorityQueue.h"

#include <utility>  // std::swap

namespace resq {

EmergencyPriorityQueue::EmergencyPriorityQueue()
    : nextSequence_(kFirstSequenceNumber) {}

// --- index helpers ----------------------------------------------------------

std::size_t EmergencyPriorityQueue::parentIndex(std::size_t index) {
    return (index - 1) / 2;
}

std::size_t EmergencyPriorityQueue::leftChildIndex(std::size_t index) {
    return 2 * index + 1;
}

std::size_t EmergencyPriorityQueue::rightChildIndex(std::size_t index) {
    return 2 * index + 2;
}

// --- heapify-up -------------------------------------------------------------
// Used after insertion. The new element was placed at the END of the array, so
// it may "come before" its parent. While that is true, swap them and continue
// from the parent's position. At most one swap per tree level -> O(log n).
void EmergencyPriorityQueue::heapifyUp(std::size_t index) {
    while (index > 0) {
        const std::size_t parent = parentIndex(index);

        // Heap rule satisfied: the parent already comes first. Stop.
        if (!comesBefore(heap_[index], heap_[parent])) {
            break;
        }

        std::swap(heap_[index], heap_[parent]);
        index = parent;
    }
}

// --- heapify-down -----------------------------------------------------------
// Used after extraction. The last element was moved to the root, so it may
// come AFTER one of its children. Find which of {element, left, right} must be
// served first; if it is a child, swap and continue from there.
// At most one swap per tree level -> O(log n).
void EmergencyPriorityQueue::heapifyDown(std::size_t index) {
    const std::size_t count = heap_.size();

    while (true) {
        const std::size_t left = leftChildIndex(index);
        const std::size_t right = rightChildIndex(index);

        // `first` = position holding the emergency that must come first among
        // the element itself and its (existing) children.
        std::size_t first = index;

        if (left < count && comesBefore(heap_[left], heap_[first])) {
            first = left;
        }
        if (right < count && comesBefore(heap_[right], heap_[first])) {
            first = right;
        }

        // The element is already in front of both children. Stop.
        if (first == index) {
            break;
        }

        std::swap(heap_[index], heap_[first]);
        index = first;
    }
}

// --- public operations ------------------------------------------------------

std::optional<Emergency> EmergencyPriorityQueue::insert(Emergency emergency) {
    // 0. Refuse values that are not a real priority (see isValidPriority).
    //    Nothing is changed, so no sequence number is wasted.
    if (!isValidPriority(emergency.priority)) {
        return std::nullopt;
    }

    // 1. Stamp the arrival order. The counter only ever grows and is never
    //    reused, even after emergencies leave the queue. This is what makes
    //    "equal priority -> first in, first out" work.
    emergency.sequence = nextSequence_;
    emergency.id = makeEmergencyId(nextSequence_);
    emergency.status = EmergencyStatus::Pending;
    ++nextSequence_;

    // 2. Put it at the end of the array (the next free leaf of the tree).
    heap_.push_back(emergency);

    // 3. Repair the heap rule.
    heapifyUp(heap_.size() - 1);

    return emergency;
}

bool EmergencyPriorityQueue::insertRestored(const Emergency& emergency) {
    if (!isValidPriority(emergency.priority) || emergency.sequence < kFirstSequenceNumber) {
        return false;
    }

    Emergency restored = emergency;
    restored.status = EmergencyStatus::Pending;

    heap_.push_back(restored);
    heapifyUp(heap_.size() - 1);

    // Keep the counter ahead of every sequence number we have ever seen.
    advanceNextSequenceTo(restored.sequence + 1);
    return true;
}

int EmergencyPriorityQueue::nextSequence() const {
    return nextSequence_;
}

void EmergencyPriorityQueue::advanceNextSequenceTo(int value) {
    if (value > nextSequence_) {
        nextSequence_ = value;
    }
}

std::optional<Emergency> EmergencyPriorityQueue::peek() const {
    if (heap_.empty()) {
        return std::nullopt;
    }
    return heap_.front();  // the root is always the next emergency to serve
}

std::optional<Emergency> EmergencyPriorityQueue::extractNext() {
    if (heap_.empty()) {
        return std::nullopt;
    }

    // 1. Remember the root: it is the answer.
    const Emergency next = heap_.front();

    // 2. Move the LAST element into the root's place and shrink the array.
    //    (Removing the last element is cheap; removing the root directly
    //    would leave a hole.)
    heap_.front() = heap_.back();
    heap_.pop_back();

    // 3. The moved element may be in the wrong place: push it down.
    if (!heap_.empty()) {
        heapifyDown(0);
    }

    return next;
}

bool EmergencyPriorityQueue::empty() const {
    return heap_.empty();
}

std::size_t EmergencyPriorityQueue::size() const {
    return heap_.size();
}

std::vector<Emergency> EmergencyPriorityQueue::snapshotInOrder() const {
    // Work on a COPY so the real queue is untouched, then extract everything.
    EmergencyPriorityQueue copy = *this;

    std::vector<Emergency> ordered;
    ordered.reserve(copy.size());
    while (!copy.empty()) {
        ordered.push_back(*copy.extractNext());
    }
    return ordered;
}

bool EmergencyPriorityQueue::isValidHeap() const {
    return satisfiesHeapRule(heap_);
}

bool EmergencyPriorityQueue::satisfiesHeapRule(const std::vector<Emergency>& items) {
    // Every element (except the root) must NOT come before its parent.
    for (std::size_t index = 1; index < items.size(); ++index) {
        if (comesBefore(items[index], items[parentIndex(index)])) {
            return false;
        }
    }
    return true;
}

}  // namespace resq
