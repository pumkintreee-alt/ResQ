// Graph.h
// ---------------------------------------------------------------------------
// A WEIGHTED, DIRECTED road graph stored as an ADJACENCY LIST.
//
//   vertex  = a location (junction, hospital, ambulance base...) with an id
//             such as "N07" and a meaningful name
//   edge    = a road between two locations, weighted by its length in km
//
// Adjacency list: for every vertex we keep a small vector of the roads that
// leave it.   adjacency_[3] = { {to 1, 2.5 km}, {to 7, 0.8 km} }
// A bidirectional road A-B is stored twice; a one-way road is stored only in its permitted direction.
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
    int edgeId = -1;    // physical road-segment id (both directions share it)
    std::string highway; // OSM road class (primary, residential, service...)
    double maxSpeedKmh = 0.0; // 0 when OSM has no explicit maxspeed tag
};

struct GeoPoint {
    double latitude = 0.0;
    double longitude = 0.0;
    bool valid = false;
};

class Graph {
public:
    // Adds a location. Rejected when the id or name is empty, or the id exists.
    OpResult addVertex(const std::string& id, const std::string& name);
    OpResult addVertex(const std::string& id, const std::string& name,
                       double latitude, double longitude);
    OpResult setCoordinates(const std::string& id, double latitude, double longitude);
    bool hasCoordinates(int index) const;
    const GeoPoint& coordinatesOf(int index) const;

    // Adds an undirected road. Rejected when: a location is unknown, both ends
    // are the same location, the distance is not a finite number > 0 (this
    // also rejects NaN, infinity, zero and negatives), or the road already exists.
    OpResult addRoad(const std::string& idA, const std::string& idB,
                     double distanceKm, const std::string& roadName = "");

    // Adds an OSM road segment. When bidirectional is false only A -> B is
    // traversable. Parallel OSM segments are allowed because separate ways can
    // connect the same pair of junctions.
    OpResult addDirectedRoad(const std::string& idA, const std::string& idB,
                             double distanceKm, const std::string& roadName,
                             const std::string& highway, double maxSpeedKmh,
                             bool bidirectional, bool allowParallel = true,
                             const std::string& osmWayId = "");

    bool hasVertex(const std::string& id) const;
    // Returns the vertex index, or -1 for an unknown id.
    int indexOf(const std::string& id) const;

    // Throw std::out_of_range for an invalid index (callers check first).
    const std::string& idOf(int index) const;
    const std::string& nameOf(int index) const;

    std::size_t vertexCount() const;
    std::size_t roadCount() const;  // each physical OSM segment counts once

    // Roads leaving a vertex. Throws std::out_of_range for an invalid index.
    const std::vector<Road>& roadsFrom(int index) const;

    // The physical way endpoints for `edgeId` (0 .. roadCount()-1), in source order.
    // For one-way segments this is the forward direction. Throws for an invalid id.
    int edgeEndA(int edgeId) const;
    int edgeEndB(int edgeId) const;
    double edgeDistanceKm(int edgeId) const;
    const std::string& edgeRoadName(int edgeId) const;
    const std::string& edgeHighway(int edgeId) const;
    const std::string& edgeOsmWayId(int edgeId) const;
    double edgeMaxSpeedKmh(int edgeId) const;
    bool edgeBidirectional(int edgeId) const;
    // Edge id of a traversable road from indexA to indexB, or -1 when absent.
    int edgeIdBetween(int indexA, int indexB) const;

    // Breadth-first search. result[v] is true when v can be reached from
    // `source` (an unknown source reaches nothing). Isolated vertices are
    // allowed in the graph; they are simply never reached.
    std::vector<bool> reachableFrom(int source) const;

    // True when the underlying road topology is connected, ignoring one-way direction.
    // Use reachableFrom() to test actual directed travel from a particular source.
    bool isConnected() const;

private:
    std::vector<std::string> ids_;
    std::vector<std::string> names_;
    std::vector<std::vector<Road>> adjacency_;       // directed adjacency list
    std::vector<GeoPoint> coordinates_;              // coordinates for map rendering
    std::unordered_map<std::string, int> indexById_; // id -> vertex index
    std::size_t roadCount_ = 0;
    std::vector<std::pair<int, int>> edgeEnds_;       // edgeId -> physical way direction A -> B
    std::vector<double> edgeDistances_;
    std::vector<std::string> edgeRoadNames_;
    std::vector<std::string> edgeHighways_;
    std::vector<std::string> edgeOsmWayIds_;
    std::vector<double> edgeMaxSpeeds_;
    std::vector<bool> edgeBidirectional_;
};

}  // namespace resq

#endif  // RESQ_CORE_GRAPH_H
