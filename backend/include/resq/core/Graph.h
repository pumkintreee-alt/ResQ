// Graph.h
// ---------------------------------------------------------------------------
// A WEIGHTED, UNDIRECTED graph stored as an ADJACENCY LIST.
//
//   vertex  = a location (junction, hospital, ambulance base...) with an id
//             such as "N07" and a meaningful name
//   edge    = a road between two locations, weighted by its length in km
//
// Adjacency list: for every vertex we keep a small vector of the roads that
// leave it.   adjacency_[3] = { {to 1, 2.5 km}, {to 7, 0.8 km} }
// An undirected road A-B is stored twice: once in A's list, once in B's list.
//
// Why a list and not a matrix? Road networks are SPARSE (each junction touches
// only a few roads). A V x V matrix would be almost all zeros.
//
// Complexity (V vertices, E roads, d = roads at one vertex):
//   addVertex      O(1) on average        indexOf / hasVertex  O(1) on average
//   addRoad        O(d)  (duplicate check) roadsFrom           O(1)
//   reachableFrom  O(V + E) (BFS)
//   Space          O(V + E)
// ---------------------------------------------------------------------------
#ifndef RESQ_CORE_GRAPH_H
#define RESQ_CORE_GRAPH_H

#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "resq/domain/OpResult.h"

namespace resq {

// One directed half of a road, as stored in an adjacency list.
struct Road {
    int to;             // index of the vertex at the other end
    double distanceKm;  // always > 0
    std::string roadName;
    int edgeId = -1;    // number of the undirected road (0,1,2...): both halves share it,
                        // so traffic can be stored once per road
};

class Graph {
public:
    // Adds a location. Rejected when the id or name is empty, or the id exists.
    OpResult addVertex(const std::string& id, const std::string& name);

    // Adds an undirected road. Rejected when: a location is unknown, both ends
    // are the same location, the distance is not a finite number > 0 (this
    // also rejects NaN, infinity, zero and negatives), or the road already exists.
    OpResult addRoad(const std::string& idA, const std::string& idB,
                     double distanceKm, const std::string& roadName = "");

    bool hasVertex(const std::string& id) const;
    // Returns the vertex index, or -1 for an unknown id.
    int indexOf(const std::string& id) const;

    // Throw std::out_of_range for an invalid index (callers check first).
    const std::string& idOf(int index) const;
    const std::string& nameOf(int index) const;

    std::size_t vertexCount() const;
    std::size_t roadCount() const;  // an undirected road counts once

    // Roads leaving a vertex. Throws std::out_of_range for an invalid index.
    const std::vector<Road>& roadsFrom(int index) const;

    // The two ends of undirected road `edgeId` (0 .. roadCount()-1), in the order
    // they were given to addRoad. Throws std::out_of_range for an invalid id.
    int edgeEndA(int edgeId) const;
    int edgeEndB(int edgeId) const;
    // Edge id of the road between two vertices, or -1 when there is none.
    int edgeIdBetween(int indexA, int indexB) const;

    // Breadth-first search. result[v] is true when v can be reached from
    // `source` (an unknown source reaches nothing). Isolated vertices are
    // allowed in the graph; they are simply never reached.
    std::vector<bool> reachableFrom(int source) const;

    // True when every vertex can be reached from every other vertex.
    bool isConnected() const;

private:
    std::vector<std::string> ids_;
    std::vector<std::string> names_;
    std::vector<std::vector<Road>> adjacency_;       // the adjacency list
    std::unordered_map<std::string, int> indexById_; // id -> vertex index
    std::size_t roadCount_ = 0;
    std::vector<std::pair<int, int>> edgeEnds_;       // edgeId -> (vertex A, vertex B)
};

}  // namespace resq

#endif  // RESQ_CORE_GRAPH_H
