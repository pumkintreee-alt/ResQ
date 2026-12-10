// Dijkstra.cpp
#include "resq/core/Dijkstra.h"

#include <algorithm>
#include <cstddef>
#include <limits>

#include "resq/core/VertexMinHeap.h"

namespace resq {

const char* traceEventTypeToString(TraceEventType type) {
    switch (type) {
        case TraceEventType::Start:   return "start";
        case TraceEventType::Visit:   return "visit";
        case TraceEventType::Examine: return "examine";
        case TraceEventType::Relax:   return "relax";
        case TraceEventType::Reject:  return "reject";
        case TraceEventType::Blocked: return "blocked";
        case TraceEventType::Finish:  return "finish";
    }
    return "start";
}

PathResult findPath(const Graph& graph, int source, int target, const TrafficMap* traffic,
                    DijkstraTrace* trace) {
    PathResult result;  // starts as "not reachable"
    if (trace != nullptr) {
        trace->source = source;
        trace->target = target;
        trace->events.clear();
    }

    const int vertexCount = static_cast<int>(graph.vertexCount());
    if (source < 0 || source >= vertexCount || target < 0 || target >= vertexCount) {
        return result;
    }

    const double infinity = std::numeric_limits<double>::infinity();
    const std::size_t count = graph.vertexCount();

    // cost[v]:     cheapest traffic-adjusted cost source -> v found so far (infinity = not found)
    // physical[v]: real length (km) of that cheapest route
    // previous[v]: vertex just before v on that route (-1 = none)
    // viaEdge[v]:  road used to arrive at v on that route (-1 = none)
    // finished[v]: true once v was visited (its cost is final)
    std::vector<double> cost(count, infinity);
    std::vector<double> physical(count, infinity);
    std::vector<int> previous(count, -1);
    std::vector<int> viaEdge(count, -1);
    std::vector<bool> finished(count, false);

    VertexMinHeap frontier;
    cost[static_cast<std::size_t>(source)] = 0.0;
    physical[static_cast<std::size_t>(source)] = 0.0;
    frontier.push(0.0, source);
    if (trace != nullptr) {
        TraceEvent event;
        event.type = TraceEventType::Start;
        event.vertex = source;
        event.costAfter = 0.0;
        trace->events.push_back(event);
    }

    bool targetVisited = false;
    while (!frontier.empty()) {
        const HeapEntry smallest = frontier.pop();
        const int current = smallest.vertex;
        const std::size_t currentIndex = static_cast<std::size_t>(current);

        // Lazy deletion: we cannot lower an entry already inside the heap, so a
        // NEW entry is pushed whenever a cheaper route is found. The older,
        // costlier entry is recognised here and skipped.
        if (finished[currentIndex] || smallest.cost > cost[currentIndex]) {
            continue;
        }
        finished[currentIndex] = true;  // cost[current] is now final
        if (trace != nullptr) {
            TraceEvent event;
            event.type = TraceEventType::Visit;
            event.vertex = current;
            event.costAfter = cost[currentIndex];
            trace->events.push_back(event);
        }

        // The first time the target is taken out, its cost is final.
        if (current == target) {
            targetVisited = true;
            break;
        }

        // Relaxation: can we reach a neighbour more cheaply through `current`?
        for (const Road& road : graph.roadsFrom(current)) {
            const std::size_t next = static_cast<std::size_t>(road.to);
            if (finished[next]) {
                continue;  // already final: nothing can improve it
            }

            const TrafficLevel level = traffic != nullptr ? trafficOf(*traffic, road.edgeId)
                                                          : TrafficLevel::Clear;
            if (level == TrafficLevel::Blocked) {
                if (trace != nullptr) {
                    TraceEvent event;
                    event.type = TraceEventType::Blocked;
                    event.vertex = current;
                    event.neighbour = road.to;
                    event.edgeId = road.edgeId;
                    trace->events.push_back(event);
                }
                continue;  // a blocked road can not be driven
            }

            const double viaCurrent = cost[currentIndex] + road.distanceKm * trafficMultiplier(level);
            const bool improves = viaCurrent < cost[next];
            if (trace != nullptr) {
                TraceEvent examine;
                examine.type = TraceEventType::Examine;
                examine.vertex = current;
                examine.neighbour = road.to;
                examine.edgeId = road.edgeId;
                examine.costBefore = cost[next];
                examine.costAfter = viaCurrent;
                trace->events.push_back(examine);

                TraceEvent outcome = examine;
                outcome.type = improves ? TraceEventType::Relax : TraceEventType::Reject;
                trace->events.push_back(outcome);
            }
            if (improves) {
                cost[next] = viaCurrent;
                physical[next] = physical[currentIndex] + road.distanceKm;
                previous[next] = current;
                viaEdge[next] = road.edgeId;
                frontier.push(viaCurrent, road.to);
            }
        }
    }

    if (trace != nullptr) {
        TraceEvent event;
        event.type = TraceEventType::Finish;
        event.vertex = target;
        // infinity = "the target was never reached" (the API turns it into null)
        event.costAfter = targetVisited ? cost[static_cast<std::size_t>(target)] : infinity;
        trace->events.push_back(event);
    }

    // Never reached: different connected part, or every road to it is blocked.
    if (cost[static_cast<std::size_t>(target)] == infinity) {
        return result;
    }

    // ROUTE RECONSTRUCTION: walk backwards from the target using `previous`
    // until we reach the source (whose previous is -1), then reverse.
    for (int at = target; at != -1; at = previous[static_cast<std::size_t>(at)]) {
        result.path.push_back(at);
        if (viaEdge[static_cast<std::size_t>(at)] != -1) {
            result.edgeIds.push_back(viaEdge[static_cast<std::size_t>(at)]);
        }
    }
    std::reverse(result.path.begin(), result.path.end());
    std::reverse(result.edgeIds.begin(), result.edgeIds.end());

    result.reachable = true;
    result.costKm = cost[static_cast<std::size_t>(target)];
    result.distanceKm = physical[static_cast<std::size_t>(target)];
    return result;
}

PathResult shortestPath(const Graph& graph, int source, int target) {
    return findPath(graph, source, target, nullptr, nullptr);
}

}  // namespace resq
