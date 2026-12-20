// test_graph.cpp - tests for Graph (adjacency list, validation, BFS)
#include <cmath>
#include <limits>
#include <string>

#include "TestHelper.h"
#include "resq/core/Graph.h"

using namespace resq;

namespace {

bool failedWith(const OpResult& result, const char* code) {
    return !result.ok && result.code == code;
}

void addVertexStoresIdAndName() {
    Graph graph;
    CHECK(graph.addVertex("A", "Location A").ok);
    CHECK_EQ(graph.vertexCount(), static_cast<std::size_t>(1));
    CHECK(graph.hasVertex("A"));
    CHECK_EQ(graph.indexOf("A"), 0);
    CHECK_EQ(graph.idOf(0), std::string("A"));
    CHECK_EQ(graph.nameOf(0), std::string("Location A"));
    CHECK(!graph.hasVertex("B"));
    CHECK_EQ(graph.indexOf("B"), -1);
}

void addVertexRejectsEmptyAndDuplicateValues() {
    Graph graph;
    CHECK(failedWith(graph.addVertex("", "No id"), errors::kInvalidField));
    CHECK(failedWith(graph.addVertex("A", ""), errors::kInvalidField));
    CHECK(graph.addVertex("A", "First").ok);
    CHECK(failedWith(graph.addVertex("A", "Second"), errors::kDuplicateLocation));
    CHECK_EQ(graph.vertexCount(), static_cast<std::size_t>(1));
    CHECK_EQ(graph.nameOf(0), std::string("First"));  // duplicate did not overwrite
}

void addRoadStoresTheRoadInBothDirections() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    CHECK(graph.addVertex("B", "B").ok);
    CHECK(graph.addRoad("A", "B", 2.5, "Test Road").ok);

    CHECK_EQ(graph.roadCount(), static_cast<std::size_t>(1));  // counted once
    const int a = graph.indexOf("A");
    const int b = graph.indexOf("B");

    CHECK_EQ(graph.roadsFrom(a).size(), static_cast<std::size_t>(1));
    CHECK_EQ(graph.roadsFrom(b).size(), static_cast<std::size_t>(1));
    CHECK_EQ(graph.roadsFrom(a)[0].to, b);
    CHECK_EQ(graph.roadsFrom(b)[0].to, a);
    CHECK_EQ(graph.roadsFrom(a)[0].distanceKm, 2.5);
    CHECK_EQ(graph.roadsFrom(b)[0].distanceKm, 2.5);
    CHECK_EQ(graph.roadsFrom(a)[0].roadName, std::string("Test Road"));
}


void directedRoadsRespectOneWayAndKeepCoordinates() {
    Graph graph;
    CHECK(graph.addVertex("A", "A", 30.1, 67.1).ok);
    CHECK(graph.addVertex("B", "B", 30.2, 67.2).ok);
    CHECK(graph.addDirectedRoad("A", "B", 1.25, "One Way", "primary", 50.0, false).ok);
    const int a = graph.indexOf("A");
    const int b = graph.indexOf("B");
    CHECK_EQ(graph.roadCount(), static_cast<std::size_t>(1));
    CHECK_EQ(graph.roadsFrom(a).size(), static_cast<std::size_t>(1));
    CHECK(graph.roadsFrom(b).empty());
    CHECK_EQ(graph.edgeIdBetween(a, b), 0);
    CHECK_EQ(graph.edgeIdBetween(b, a), -1);
    CHECK(!graph.edgeBidirectional(0));
    CHECK_EQ(graph.edgeHighway(0), std::string("primary"));
    CHECK_EQ(graph.edgeMaxSpeedKmh(0), 50.0);
    CHECK(graph.hasCoordinates(a));
    CHECK_EQ(graph.coordinatesOf(a).latitude, 30.1);
    CHECK(!graph.hasCoordinates(99));
    CHECK(graph.isConnected()); // physical topology is connected; travel remains one-way.
    CHECK(graph.reachableFrom(a)[static_cast<std::size_t>(b)]);
    CHECK(!graph.reachableFrom(b)[static_cast<std::size_t>(a)]);
}


void osmWayIdIsRetainedForMapLabels() {
    Graph graph;
    CHECK(graph.addVertex("A", "A", 30.1, 67.1).ok);
    CHECK(graph.addVertex("B", "B", 30.2, 67.2).ok);
    CHECK(graph.addDirectedRoad("A", "B", 1.25, "Jinnah Road", "primary", 50.0,
                                false, true, "osmway:12345").ok);
    CHECK_EQ(graph.edgeOsmWayId(0), std::string("osmway:12345"));
}

void addRoadRejectsUnknownLocations() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    CHECK(failedWith(graph.addRoad("A", "Z", 1.0), errors::kUnknownLocation));
    CHECK(failedWith(graph.addRoad("Z", "A", 1.0), errors::kUnknownLocation));
    CHECK_EQ(graph.roadCount(), static_cast<std::size_t>(0));
}

void addRoadRejectsSelfLoops() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    CHECK(failedWith(graph.addRoad("A", "A", 1.0), errors::kInvalidRoad));
    CHECK_EQ(graph.roadCount(), static_cast<std::size_t>(0));
}

void addRoadRejectsInvalidDistances() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    CHECK(graph.addVertex("B", "B").ok);

    const double invalidDistances[] = {
        0.0, -1.0, -0.0001,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity()};
    for (double distance : invalidDistances) {
        CHECK(failedWith(graph.addRoad("A", "B", distance), errors::kInvalidDistance));
    }
    // Nothing was stored by any of the rejected calls.
    CHECK_EQ(graph.roadCount(), static_cast<std::size_t>(0));
    CHECK(graph.roadsFrom(0).empty());
    CHECK(graph.roadsFrom(1).empty());
}

void addRoadRejectsDuplicateRoadsInEitherOrder() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    CHECK(graph.addVertex("B", "B").ok);
    CHECK(graph.addRoad("A", "B", 1.0).ok);
    CHECK(failedWith(graph.addRoad("A", "B", 2.0), errors::kDuplicateRoad));
    CHECK(failedWith(graph.addRoad("B", "A", 2.0), errors::kDuplicateRoad));
    CHECK_EQ(graph.roadCount(), static_cast<std::size_t>(1));
    CHECK_EQ(graph.roadsFrom(0)[0].distanceKm, 1.0);  // original road unchanged
}

void invalidIndexesAreCheckedNotUndefined() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    bool threw = false;
    try {
        graph.idOf(5);
    } catch (const std::out_of_range&) {
        threw = true;
    }
    CHECK(threw);
}

void isolatedVertexIsAllowedAndUnreachable() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    CHECK(graph.addVertex("B", "B").ok);
    CHECK(graph.addVertex("LONE", "Isolated").ok);
    CHECK(graph.addRoad("A", "B", 1.0).ok);

    const std::vector<bool> fromA = graph.reachableFrom(graph.indexOf("A"));
    CHECK(fromA[0]);
    CHECK(fromA[1]);
    CHECK(!fromA[2]);
    CHECK(!graph.isConnected());

    const std::vector<bool> fromLone = graph.reachableFrom(graph.indexOf("LONE"));
    CHECK(fromLone[2]);   // a vertex always reaches itself
    CHECK(!fromLone[0]);
}

void connectedGraphIsDetectedAndEmptyGraphIsConnected() {
    Graph empty;
    CHECK(empty.isConnected());

    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    CHECK(graph.addVertex("B", "B").ok);
    CHECK(graph.addVertex("C", "C").ok);
    CHECK(graph.addRoad("A", "B", 1.0).ok);
    CHECK(graph.addRoad("B", "C", 1.0).ok);
    CHECK(graph.isConnected());
}

void reachableFromUnknownSourceReachesNothing() {
    Graph graph;
    CHECK(graph.addVertex("A", "A").ok);
    const std::vector<bool> none = graph.reachableFrom(99);
    CHECK_EQ(none.size(), static_cast<std::size_t>(1));
    CHECK(!none[0]);
}

}  // namespace

void runGraphTests() {
    RUN_TEST(addVertexStoresIdAndName);
    RUN_TEST(addVertexRejectsEmptyAndDuplicateValues);
    RUN_TEST(addRoadStoresTheRoadInBothDirections);
    RUN_TEST(directedRoadsRespectOneWayAndKeepCoordinates);
    RUN_TEST(osmWayIdIsRetainedForMapLabels);
    RUN_TEST(addRoadRejectsUnknownLocations);
    RUN_TEST(addRoadRejectsSelfLoops);
    RUN_TEST(addRoadRejectsInvalidDistances);
    RUN_TEST(addRoadRejectsDuplicateRoadsInEitherOrder);
    RUN_TEST(invalidIndexesAreCheckedNotUndefined);
    RUN_TEST(isolatedVertexIsAllowedAndUnreachable);
    RUN_TEST(connectedGraphIsDetectedAndEmptyGraphIsConnected);
    RUN_TEST(reachableFromUnknownSourceReachesNothing);
}
