// Graph.cpp
#include "resq/core/Graph.h"

#include <cmath>
#include <queue>

namespace resq {

OpResult Graph::addVertex(const std::string& id, const std::string& name) {
    if (id.empty()) {
        return OpResult::failure(errors::kInvalidField, "Location id must not be empty.");
    }
    if (name.empty()) {
        return OpResult::failure(errors::kInvalidField, "Location name must not be empty.");
    }
    if (indexById_.count(id) > 0) {
        return OpResult::failure(errors::kDuplicateLocation,
                                 "Location id '" + id + "' already exists.");
    }

    const int newIndex = static_cast<int>(ids_.size());
    ids_.push_back(id);
    names_.push_back(name);
    adjacency_.emplace_back();  // a new, empty list of roads
    indexById_[id] = newIndex;
    return OpResult::success();
}

OpResult Graph::addRoad(const std::string& idA, const std::string& idB,
                        double distanceKm, const std::string& roadName) {
    const int a = indexOf(idA);
    const int b = indexOf(idB);
    if (a < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + idA + "'.");
    }
    if (b < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + idB + "'.");
    }
    if (a == b) {
        return OpResult::failure(errors::kInvalidRoad,
                                 "A road must connect two different locations.");
    }
    // NaN compares false with everything, so "distance <= 0" alone would let
    // NaN through. std::isfinite rejects NaN and +/- infinity as well.
    if (!std::isfinite(distanceKm) || distanceKm <= 0.0) {
        return OpResult::failure(errors::kInvalidDistance,
                                 "Road distance must be a positive number of kilometres.");
    }
    for (const Road& existing : adjacency_[static_cast<std::size_t>(a)]) {
        if (existing.to == b) {
            return OpResult::failure(errors::kDuplicateRoad,
                                     "A road between '" + idA + "' and '" + idB + "' already exists.");
        }
    }

    // Undirected road = one entry in each vertex's list.
    const int edgeId = static_cast<int>(roadCount_);
    adjacency_[static_cast<std::size_t>(a)].push_back(Road{b, distanceKm, roadName, edgeId});
    adjacency_[static_cast<std::size_t>(b)].push_back(Road{a, distanceKm, roadName, edgeId});
    edgeEnds_.emplace_back(a, b);
    ++roadCount_;
    return OpResult::success();
}

bool Graph::hasVertex(const std::string& id) const {
    return indexById_.count(id) > 0;
}

int Graph::indexOf(const std::string& id) const {
    const auto found = indexById_.find(id);
    return found == indexById_.end() ? -1 : found->second;
}

const std::string& Graph::idOf(int index) const {
    return ids_.at(static_cast<std::size_t>(index));  // .at() checks the range
}

const std::string& Graph::nameOf(int index) const {
    return names_.at(static_cast<std::size_t>(index));
}

std::size_t Graph::vertexCount() const { return ids_.size(); }
std::size_t Graph::roadCount() const { return roadCount_; }

const std::vector<Road>& Graph::roadsFrom(int index) const {
    return adjacency_.at(static_cast<std::size_t>(index));
}

int Graph::edgeEndA(int edgeId) const { return edgeEnds_.at(static_cast<std::size_t>(edgeId)).first; }
int Graph::edgeEndB(int edgeId) const { return edgeEnds_.at(static_cast<std::size_t>(edgeId)).second; }

int Graph::edgeIdBetween(int indexA, int indexB) const {
    if (indexA < 0 || static_cast<std::size_t>(indexA) >= ids_.size()) {
        return -1;
    }
    for (const Road& road : adjacency_[static_cast<std::size_t>(indexA)]) {
        if (road.to == indexB) {
            return road.edgeId;
        }
    }
    return -1;
}

// Breadth-first search: visit the source, then everything one road away, then
// two roads away, ... using a FIFO queue. Every vertex is queued at most once
// and every road is looked at twice (once from each end): O(V + E).
std::vector<bool> Graph::reachableFrom(int source) const {
    std::vector<bool> visited(ids_.size(), false);
    if (source < 0 || static_cast<std::size_t>(source) >= ids_.size()) {
        return visited;
    }

    std::queue<int> toVisit;
    visited[static_cast<std::size_t>(source)] = true;
    toVisit.push(source);

    while (!toVisit.empty()) {
        const int current = toVisit.front();
        toVisit.pop();
        for (const Road& road : adjacency_[static_cast<std::size_t>(current)]) {
            if (!visited[static_cast<std::size_t>(road.to)]) {
                visited[static_cast<std::size_t>(road.to)] = true;
                toVisit.push(road.to);
            }
        }
    }
    return visited;
}

bool Graph::isConnected() const {
    if (ids_.empty()) {
        return true;  // nothing to disconnect
    }
    const std::vector<bool> visited = reachableFrom(0);
    for (bool reached : visited) {
        if (!reached) {
            return false;
        }
    }
    return true;
}

}  // namespace resq
