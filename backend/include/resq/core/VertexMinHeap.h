// VertexMinHeap.h
// ---------------------------------------------------------------------------
// A small hand-written BINARY MIN-HEAP used INSIDE Dijkstra's algorithm.
// It stores (cost, vertex) pairs and always hands out the pair with the
// SMALLEST cost first. (The emergency queue has its own heap in
// EmergencyPriorityQueue.h; this one is for road-network search.)
//
// Same array layout as the emergency heap:
//     parent of i = (i - 1) / 2     children of i = 2i + 1 and 2i + 2
// HEAP RULE: no entry is smaller than its parent.
//
// Ties (equal cost) are broken by the smaller vertex index, so the order in
// which Dijkstra visits vertices is always the same for the same input.
//
// Complexity: push O(log n), pop O(log n), top O(1), space O(n).
// ---------------------------------------------------------------------------
#ifndef RESQ_CORE_VERTEX_MIN_HEAP_H
#define RESQ_CORE_VERTEX_MIN_HEAP_H

#include <cstddef>
#include <vector>

namespace resq {

struct HeapEntry {
    double cost = 0.0;
    int vertex = -1;
};

class VertexMinHeap {
public:
    void push(double cost, int vertex);   // heapify-up
    HeapEntry top() const;                // smallest entry; the heap must not be empty
    HeapEntry pop();                      // removes and returns it (heapify-down); must not be empty
    bool empty() const;
    std::size_t size() const;
    bool isValidHeap() const;             // checks the heap rule, O(n) (used by the tests)

private:
    static bool smaller(const HeapEntry& a, const HeapEntry& b);
    void heapifyUp(std::size_t index);
    void heapifyDown(std::size_t index);

    std::vector<HeapEntry> items_;
};

}  // namespace resq

#endif  // RESQ_CORE_VERTEX_MIN_HEAP_H
