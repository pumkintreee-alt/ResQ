// VertexMinHeap.cpp
#include "resq/core/VertexMinHeap.h"

#include <stdexcept>
#include <utility>

namespace resq {

// True when `a` must come out BEFORE `b`: lower cost first, then lower vertex.
bool VertexMinHeap::smaller(const HeapEntry& a, const HeapEntry& b) {
    if (a.cost != b.cost) {
        return a.cost < b.cost;
    }
    return a.vertex < b.vertex;
}

void VertexMinHeap::push(double cost, int vertex) {
    items_.push_back(HeapEntry{cost, vertex});  // put it at the end ...
    heapifyUp(items_.size() - 1);               // ... then let it float up
}

HeapEntry VertexMinHeap::top() const {
    if (items_.empty()) {
        throw std::out_of_range("VertexMinHeap::top on an empty heap");
    }
    return items_.front();
}

HeapEntry VertexMinHeap::pop() {
    if (items_.empty()) {
        throw std::out_of_range("VertexMinHeap::pop on an empty heap");
    }
    const HeapEntry smallest = items_.front();
    items_.front() = items_.back();  // move the last entry to the root ...
    items_.pop_back();
    if (!items_.empty()) {
        heapifyDown(0);              // ... and let it sink to its place
    }
    return smallest;
}

bool VertexMinHeap::empty() const { return items_.empty(); }
std::size_t VertexMinHeap::size() const { return items_.size(); }

void VertexMinHeap::heapifyUp(std::size_t index) {
    while (index > 0) {
        const std::size_t parent = (index - 1) / 2;
        if (!smaller(items_[index], items_[parent])) {
            break;  // parent is already smaller: heap rule holds
        }
        std::swap(items_[index], items_[parent]);
        index = parent;
    }
}

void VertexMinHeap::heapifyDown(std::size_t index) {
    const std::size_t count = items_.size();
    while (true) {
        const std::size_t left = 2 * index + 1;
        const std::size_t right = 2 * index + 2;
        std::size_t best = index;
        if (left < count && smaller(items_[left], items_[best])) best = left;
        if (right < count && smaller(items_[right], items_[best])) best = right;
        if (best == index) {
            break;
        }
        std::swap(items_[index], items_[best]);
        index = best;
    }
}

bool VertexMinHeap::isValidHeap() const {
    for (std::size_t i = 1; i < items_.size(); ++i) {
        if (smaller(items_[i], items_[(i - 1) / 2])) {
            return false;
        }
    }
    return true;
}

}  // namespace resq
