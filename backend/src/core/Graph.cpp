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
    coordinates_.emplace_back();
    indexById_[id] = newIndex;
    return OpResult::success();
}

OpResult Graph::addVertex(const std::string& id, const std::string& name,
                          double latitude, double longitude) {
    if (!std::isfinite(latitude) || latitude < -90.0 || latitude > 90.0 ||
        !std::isfinite(longitude) || longitude < -180.0 || longitude > 180.0) {
        return OpResult::failure(errors::kInvalidField, "Location coordinates are out of range.");
    }
    OpResult result = addVertex(id, name);
    if (!result.ok) return result;
    coordinates_.back() = GeoPoint{latitude, longitude, true};
    return OpResult::success();
}

OpResult Graph::setCoordinates(const std::string& id, double latitude, double longitude) {
    const int index = indexOf(id);
    if (index < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + id + "'.");
    }
    if (!std::isfinite(latitude) || latitude < -90.0 || latitude > 90.0 ||
        !std::isfinite(longitude) || longitude < -180.0 || longitude > 180.0) {
        return OpResult::failure(errors::kInvalidField, "Location coordinates are out of range.");
    }
    coordinates_[static_cast<std::size_t>(index)] = GeoPoint{latitude, longitude, true};
    return OpResult::success();
}

bool Graph::hasCoordinates(int index) const {
    return index >= 0 && static_cast<std::size_t>(index) < coordinates_.size() &&
           coordinates_[static_cast<std::size_t>(index)].valid;
}

const GeoPoint& Graph::coordinatesOf(int index) const {
    return coordinates_.at(static_cast<std::size_t>(index));
}

OpResult Graph::addRoad(const std::string& idA, const std::string& idB,
                        double distanceKm, const std::string& roadName) {
    return addDirectedRoad(idA, idB, distanceKm, roadName, "", 0.0, true, false);
}

OpResult Graph::addDirectedRoad(const std::string& idA, const std::string& idB,
                                double distanceKm, const std::string& roadName,
                                const std::string& highway, double maxSpeedKmh,
                                bool bidirectional, bool allowParallel,
                                const std::string& osmWayId) {
    const int a = indexOf(idA);
    const int b = indexOf(idB);
    if (a < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + idA + "'.");
    }
    if (b < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + idB + "'.");
    }
    if (a == b) {
        return OpResult::failure(errors::kInvalidRoad, "A road must connect two different locations.");
    }
    if (!std::isfinite(distanceKm) || distanceKm <= 0.0) {
        return OpResult::failure(errors::kInvalidDistance,
                                 "Road distance must be a positive number of kilometres.");
    }
    if (!std::isfinite(maxSpeedKmh) || maxSpeedKmh < 0.0) {
        return OpResult::failure(errors::kInvalidField, "Road maxspeed must be zero (unknown) or positive.");
    }
    if (!allowParallel) {
        for (const Road& existing : adjacency_[static_cast<std::size_t>(a)]) {
            if (existing.to == b) {
                return OpResult::failure(errors::kDuplicateRoad,
                    "A road from '" + idA + "' to '" + idB + "' already exists.");
            }
        }
        if (bidirectional) {
            for (const Road& existing : adjacency_[static_cast<std::size_t>(b)]) {
                if (existing.to == a) {
                    return OpResult::failure(errors::kDuplicateRoad,
                        "A road between '" + idA + "' and '" + idB + "' already exists.");
                }
            }
        }
    }

    const int edgeId = static_cast<int>(roadCount_);
    adjacency_[static_cast<std::size_t>(a)].push_back(
        Road{b, distanceKm, roadName, edgeId, highway, maxSpeedKmh});
    if (bidirectional) {
        adjacency_[static_cast<std::size_t>(b)].push_back(
            Road{a, distanceKm, roadName, edgeId, highway, maxSpeedKmh});
    }
    edgeEnds_.emplace_back(a, b);
    edgeDistances_.push_back(distanceKm);
    edgeRoadNames_.push_back(roadName);
    edgeHighways_.push_back(highway);
    edgeOsmWayIds_.push_back(osmWayId);
    edgeMaxSpeeds_.push_back(maxSpeedKmh);
    edgeBidirectional_.push_back(bidirectional);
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
double Graph::edgeDistanceKm(int edgeId) const { return edgeDistances_.at(static_cast<std::size_t>(edgeId)); }
const std::string& Graph::edgeRoadName(int edgeId) const { return edgeRoadNames_.at(static_cast<std::size_t>(edgeId)); }
const std::string& Graph::edgeHighway(int edgeId) const { return edgeHighways_.at(static_cast<std::size_t>(edgeId)); }
const std::string& Graph::edgeOsmWayId(int edgeId) const { return edgeOsmWayIds_.at(static_cast<std::size_t>(edgeId)); }
double Graph::edgeMaxSpeedKmh(int edgeId) const { return edgeMaxSpeeds_.at(static_cast<std::size_t>(edgeId)); }
bool Graph::edgeBidirectional(int edgeId) const { return edgeBidirectional_.at(static_cast<std::size_t>(edgeId)); }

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

// Breadth-first search follows permitted road directions only. Every vertex is
// queued at most once and every directed adjacency is considered once: O(V + E).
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
    if (ids_.empty()) return true;
    std::vector<std::vector<int>> undirected(ids_.size());
    for (const auto& ends : edgeEnds_) {
        undirected[static_cast<std::size_t>(ends.first)].push_back(ends.second);
        undirected[static_cast<std::size_t>(ends.second)].push_back(ends.first);
    }
    std::vector<bool> visited(ids_.size(), false);
    std::queue<int> pending;
    visited[0] = true;
    pending.push(0);
    while (!pending.empty()) {
        const int current = pending.front();
        pending.pop();
        for (int next : undirected[static_cast<std::size_t>(current)]) {
            if (!visited[static_cast<std::size_t>(next)]) {
                visited[static_cast<std::size_t>(next)] = true;
                pending.push(next);
            }
        }
    }
    for (bool reached : visited) if (!reached) return false;
    return true;
}

}  // namespace resq
