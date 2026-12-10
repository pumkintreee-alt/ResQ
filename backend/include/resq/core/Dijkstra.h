// Dijkstra.h
// ---------------------------------------------------------------------------
// Dijkstra's SINGLE-SOURCE SHORTEST-PATH algorithm, with optional SIMULATED
// TRAFFIC and an optional step-by-step TRACE.
//
// Idea: keep, for every vertex, the cheapest cost found so far from the
// source (starting at infinity). Repeatedly take the not-yet-finished vertex
// with the SMALLEST cost, declare it final ("visit" it), and try to improve
// its neighbours ("relaxation"). A min-heap hands out the smallest cost fast.
//
// COST OF A ROAD
//   without traffic:  cost = road length (km)
//   with traffic:     cost = road length * multiplier   (see Traffic.h)
//   a BLOCKED road is never used.
//   So the route Dijkstra returns is the FASTEST route, which is not always
//   the physically shortest one.
//
// WHY NON-NEGATIVE WEIGHTS ARE REQUIRED
//   When Dijkstra takes the smallest-cost vertex u, it assumes no other route
//   to u can be cheaper, because every other route must first reach some vertex
//   that is at least as costly and then ADD more cost. A negative road could
//   SUBTRACT cost after u was finalised and make the answer wrong. Graph::addRoad
//   only accepts distances > 0 and every traffic multiplier is >= 1.
//
// Complexity (V vertices, E roads): O((V + E) log V) time, O(V + E) space.
// The priority structure is our own VertexMinHeap (no std::priority_queue).
// ---------------------------------------------------------------------------
#ifndef RESQ_CORE_DIJKSTRA_H
#define RESQ_CORE_DIJKSTRA_H

#include <vector>

#include "resq/core/Graph.h"
#include "resq/core/Traffic.h"

namespace resq {

struct PathResult {
    bool reachable = false;        // false: no usable road route (or bad input)
    double distanceKm = 0.0;       // PHYSICAL length of the route (sum of road lengths)
    double costKm = 0.0;           // traffic-adjusted cost (== distanceKm when all Clear)
    std::vector<int> path;         // vertex indices, source first, target last
    std::vector<int> edgeIds;      // road ids along the route (path.size() - 1 of them)
};

// ---- Trace: a faithful record of what the algorithm really did -------------
enum class TraceEventType {
    Start,    // the source gets cost 0 and enters the heap
    Visit,    // a vertex is taken out of the heap: its cost is now FINAL
    Examine,  // a road leaving the visited vertex is looked at
    Relax,    // ... and it gave the neighbour a CHEAPER cost (cost updated, pushed on the heap)
    Reject,   // ... and it did NOT improve the neighbour (the alternative is worse)
    Blocked,  // the road is Blocked by traffic and is skipped
    Finish    // the target was visited (or the heap ran empty: unreachable)
};

struct TraceEvent {
    TraceEventType type = TraceEventType::Start;
    int vertex = -1;        // Start/Visit/Finish: the vertex. Others: the vertex we come FROM
    int neighbour = -1;     // Examine/Relax/Reject/Blocked: the vertex at the other end
    int edgeId = -1;        // the road (Examine/Relax/Reject/Blocked)
    double costBefore = 0.0;  // Relax/Reject: neighbour's cost before (infinity = never reached)
    double costAfter = 0.0;   // Visit: final cost. Examine/Relax/Reject: cost via this road.
};

struct DijkstraTrace {
    int source = -1;
    int target = -1;
    std::vector<TraceEvent> events;  // in the exact order they happened
};

const char* traceEventTypeToString(TraceEventType type);

// The general function. `traffic` may be nullptr (= every road Clear);
// `trace` may be nullptr (= do not record).
//  - source == target       -> reachable, cost 0, path = {source}
//  - disconnected / blocked -> reachable == false, empty path
//  - an invalid index       -> reachable == false, empty path
PathResult findPath(const Graph& graph, int source, int target, const TrafficMap* traffic,
                    DijkstraTrace* trace);

// Shortest road route by LENGTH only (no traffic).
PathResult shortestPath(const Graph& graph, int source, int target);

}  // namespace resq

#endif  // RESQ_CORE_DIJKSTRA_H
