// test_dijkstra.cpp - tests for shortestPath (distance and route reconstruction)
#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "TestHelper.h"
#include "resq/core/Dijkstra.h"
#include "resq/core/Graph.h"

using namespace resq;

namespace {

const double kTolerance = 1e-9;

bool nearlyEqual(double a, double b) { return std::fabs(a - b) < kTolerance; }

// Test graph (synthetic data written only for tests):
//        A --2-- B --3-- C --1-- D --4-- E --2-- F        G (isolated)
//        |_______10_______|       B ---------20--------- E
Graph makeTestGraph() {
    Graph graph;
    for (const char* id : {"A", "B", "C", "D", "E", "F", "G"}) {
        CHECK(graph.addVertex(id, std::string("Vertex ") + id).ok);
    }
    CHECK(graph.addRoad("A", "B", 2.0).ok);
    CHECK(graph.addRoad("B", "C", 3.0).ok);
    CHECK(graph.addRoad("A", "C", 10.0).ok);  // direct but longer than A-B-C (5)
    CHECK(graph.addRoad("C", "D", 1.0).ok);
    CHECK(graph.addRoad("D", "E", 4.0).ok);
    CHECK(graph.addRoad("B", "E", 20.0).ok);
    CHECK(graph.addRoad("E", "F", 2.0).ok);
    return graph;
}

// Sum of the edge lengths along a path; negative if two neighbours on the path
// are not actually connected by a road.
double lengthOfPath(const Graph& graph, const std::vector<int>& path) {
    double total = 0.0;
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        bool found = false;
        for (const Road& road : graph.roadsFrom(path[i])) {
            if (road.to == path[i + 1]) {
                total += road.distanceKm;
                found = true;
                break;
            }
        }
        if (!found) return -1.0;
    }
    return total;
}

void shortestPathPrefersTheIndirectShorterRoute() {
    const Graph graph = makeTestGraph();
    const PathResult result = shortestPath(graph, graph.indexOf("A"), graph.indexOf("C"));
    CHECK(result.reachable);
    CHECK(nearlyEqual(result.distanceKm, 5.0));  // A-B-C, not the direct 10
    CHECK_EQ(result.path.size(), static_cast<std::size_t>(3));
    CHECK_EQ(graph.idOf(result.path[0]), std::string("A"));
    CHECK_EQ(graph.idOf(result.path[1]), std::string("B"));
    CHECK_EQ(graph.idOf(result.path[2]), std::string("C"));
}

void routeReconstructionMatchesTheDistance() {
    const Graph graph = makeTestGraph();
    const PathResult result = shortestPath(graph, graph.indexOf("A"), graph.indexOf("F"));
    CHECK(result.reachable);
    CHECK(nearlyEqual(result.distanceKm, 2.0 + 3.0 + 1.0 + 4.0 + 2.0));  // A-B-C-D-E-F = 12
    CHECK_EQ(result.path.front(), graph.indexOf("A"));
    CHECK_EQ(result.path.back(), graph.indexOf("F"));
    CHECK(nearlyEqual(lengthOfPath(graph, result.path), result.distanceKm));
}

void shortestPathWorksInBothDirections() {
    const Graph graph = makeTestGraph();
    const PathResult forward = shortestPath(graph, graph.indexOf("A"), graph.indexOf("F"));
    const PathResult backward = shortestPath(graph, graph.indexOf("F"), graph.indexOf("A"));
    CHECK(nearlyEqual(forward.distanceKm, backward.distanceKm));
    CHECK_EQ(backward.path.front(), graph.indexOf("F"));
    CHECK_EQ(backward.path.back(), graph.indexOf("A"));
}

void sourceEqualToDestinationGivesZeroDistance() {
    const Graph graph = makeTestGraph();
    const int d = graph.indexOf("D");
    const PathResult result = shortestPath(graph, d, d);
    CHECK(result.reachable);
    CHECK_EQ(result.distanceKm, 0.0);
    CHECK_EQ(result.path.size(), static_cast<std::size_t>(1));
    CHECK_EQ(result.path[0], d);
}

void disconnectedDestinationIsUnreachable() {
    const Graph graph = makeTestGraph();
    const PathResult toLone = shortestPath(graph, graph.indexOf("A"), graph.indexOf("G"));
    CHECK(!toLone.reachable);
    CHECK(toLone.path.empty());

    const PathResult fromLone = shortestPath(graph, graph.indexOf("G"), graph.indexOf("A"));
    CHECK(!fromLone.reachable);
    CHECK(fromLone.path.empty());
}

void isolatedVertexToItselfIsStillReachable() {
    const Graph graph = makeTestGraph();
    const int g = graph.indexOf("G");
    const PathResult result = shortestPath(graph, g, g);
    CHECK(result.reachable);
    CHECK_EQ(result.distanceKm, 0.0);
}

void invalidVertexIndexesAreReportedUnreachable() {
    const Graph graph = makeTestGraph();
    CHECK(!shortestPath(graph, -1, 0).reachable);
    CHECK(!shortestPath(graph, 0, 999).reachable);
    CHECK(!shortestPath(graph, 999, 999).reachable);
    Graph empty;
    CHECK(!shortestPath(empty, 0, 0).reachable);
}

void equalLengthAlternativesGiveTheSameDistance() {
    Graph graph;
    for (const char* id : {"S", "X", "Y", "T"}) CHECK(graph.addVertex(id, id).ok);
    CHECK(graph.addRoad("S", "X", 1.0).ok);
    CHECK(graph.addRoad("X", "T", 1.0).ok);
    CHECK(graph.addRoad("S", "Y", 1.0).ok);
    CHECK(graph.addRoad("Y", "T", 1.0).ok);
    const PathResult result = shortestPath(graph, graph.indexOf("S"), graph.indexOf("T"));
    CHECK(result.reachable);
    CHECK(nearlyEqual(result.distanceKm, 2.0));
    CHECK(nearlyEqual(lengthOfPath(graph, result.path), 2.0));
}

void longChainIsHandled() {
    Graph graph;
    const int length = 500;
    for (int i = 0; i < length; ++i) CHECK(graph.addVertex("V" + std::to_string(i), "v").ok);
    for (int i = 0; i + 1 < length; ++i) {
        CHECK(graph.addRoad("V" + std::to_string(i), "V" + std::to_string(i + 1), 0.5).ok);
    }
    const PathResult result = shortestPath(graph, 0, length - 1);
    CHECK(result.reachable);
    CHECK(nearlyEqual(result.distanceKm, 0.5 * (length - 1)));
    CHECK_EQ(result.path.size(), static_cast<std::size_t>(length));
}

// Independent oracle: Floyd-Warshall computes ALL pairs by a completely
// different method. Dijkstra must agree for every pair on random graphs.
void dijkstraAgreesWithFloydWarshallOnRandomGraphs() {
    std::mt19937 generator(2024);  // fixed seed: same result every run
    const double infinity = std::numeric_limits<double>::infinity();

    for (int round = 0; round < 40; ++round) {
        const std::size_t count = 2 + generator() % 9;  // 2..10 vertices
        Graph graph;
        for (std::size_t i = 0; i < count; ++i) {
            CHECK(graph.addVertex("V" + std::to_string(i), "v").ok);
        }

        std::vector<std::vector<double>> best(count, std::vector<double>(count, infinity));
        for (std::size_t i = 0; i < count; ++i) best[i][i] = 0.0;

        for (std::size_t a = 0; a < count; ++a) {
            for (std::size_t b = a + 1; b < count; ++b) {
                if (generator() % 100 < 35) {  // about 35% of possible roads exist
                    const double distance = 0.1 + static_cast<double>(generator() % 1000) / 100.0;
                    CHECK(graph.addRoad("V" + std::to_string(a), "V" + std::to_string(b), distance).ok);
                    best[a][b] = distance;
                    best[b][a] = distance;
                }
            }
        }
        for (std::size_t k = 0; k < count; ++k)
            for (std::size_t i = 0; i < count; ++i)
                for (std::size_t j = 0; j < count; ++j)
                    if (best[i][k] + best[k][j] < best[i][j]) best[i][j] = best[i][k] + best[k][j];

        for (std::size_t source = 0; source < count; ++source) {
            for (std::size_t target = 0; target < count; ++target) {
                const PathResult result =
                    shortestPath(graph, static_cast<int>(source), static_cast<int>(target));
                if (best[source][target] == infinity) {
                    CHECK(!result.reachable);
                    CHECK(result.path.empty());
                } else {
                    CHECK(result.reachable);
                    CHECK(nearlyEqual(result.distanceKm, best[source][target]));
                    CHECK(nearlyEqual(lengthOfPath(graph, result.path), result.distanceKm));
                    CHECK_EQ(result.path.front(), static_cast<int>(source));
                    CHECK_EQ(result.path.back(), static_cast<int>(target));
                }
            }
        }
    }
}

}  // namespace

void runDijkstraTests() {
    RUN_TEST(shortestPathPrefersTheIndirectShorterRoute);
    RUN_TEST(routeReconstructionMatchesTheDistance);
    RUN_TEST(shortestPathWorksInBothDirections);
    RUN_TEST(sourceEqualToDestinationGivesZeroDistance);
    RUN_TEST(disconnectedDestinationIsUnreachable);
    RUN_TEST(isolatedVertexToItselfIsStillReachable);
    RUN_TEST(invalidVertexIndexesAreReportedUnreachable);
    RUN_TEST(equalLengthAlternativesGiveTheSameDistance);
    RUN_TEST(longChainIsHandled);
    RUN_TEST(dijkstraAgreesWithFloydWarshallOnRandomGraphs);
}
