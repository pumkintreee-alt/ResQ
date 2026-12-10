// test_traffic.cpp - tests for the NEW features: traffic-adjusted routing, blocked
// roads, the Dijkstra trace, our own vertex heap, traffic-aware ambulance selection
// (with tie-breaking), the simulated trip lifecycle, traffic persistence and the
// "hospitals are not pickup areas" rule. All data below is synthetic (tests only).
#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "TestHelper.h"
#include "resq/core/Dijkstra.h"
#include "resq/core/Graph.h"
#include "resq/core/Traffic.h"
#include "resq/core/VertexMinHeap.h"
#include "resq/services/DispatchManager.h"

using namespace resq;

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

// S --1-- M --1-- T   (direct: 2 km)      S --1.5-- X --1.5-- T   (detour: 3 km)
Graph makeDiamond() {
    Graph graph;
    for (const char* id : {"S", "M", "T", "X"}) CHECK(graph.addVertex(id, std::string("Node ") + id).ok);
    CHECK(graph.addRoad("S", "M", 1.0).ok);    // road 0
    CHECK(graph.addRoad("M", "T", 1.0).ok);    // road 1
    CHECK(graph.addRoad("S", "X", 1.5).ok);    // road 2
    CHECK(graph.addRoad("X", "T", 1.5).ok);    // road 3
    return graph;
}

std::vector<std::string> idsOf(const Graph& graph, const std::vector<int>& path) {
    std::vector<std::string> ids;
    for (int v : path) ids.push_back(graph.idOf(v));
    return ids;
}

// ---------------------------------------------------------------- traffic enum
void trafficLevelsConvertAndHaveMultipliers() {
    TrafficLevel level = TrafficLevel::Clear;
    CHECK(trafficLevelFromString("heavy", level));
    CHECK(level == TrafficLevel::Heavy);
    CHECK(trafficLevelFromString("BLOCKED", level));
    CHECK(level == TrafficLevel::Blocked);
    CHECK(!trafficLevelFromString("jammed", level));
    CHECK(!trafficLevelFromString("", level));
    CHECK(near(trafficMultiplier(TrafficLevel::Clear), 1.0));
    CHECK(near(trafficMultiplier(TrafficLevel::Moderate), 1.5));
    CHECK(near(trafficMultiplier(TrafficLevel::Heavy), 2.5));
    CHECK(!isValidTrafficLevel(static_cast<TrafficLevel>(42)));
    CHECK_EQ(trafficLevelToString(TrafficLevel::Moderate), std::string("Moderate"));
}

// ---------------------------------------------------------------- our own heap
void vertexHeapReturnsSmallestFirstAndBreaksTiesByVertex() {
    VertexMinHeap heap;
    CHECK(heap.empty());
    heap.push(5.0, 1);
    heap.push(2.0, 7);
    heap.push(2.0, 3);   // same cost as vertex 7, smaller vertex index
    heap.push(9.0, 0);
    CHECK(heap.isValidHeap());
    CHECK_EQ(heap.size(), static_cast<std::size_t>(4));
    CHECK_EQ(heap.pop().vertex, 3);
    CHECK_EQ(heap.pop().vertex, 7);
    CHECK_EQ(heap.pop().vertex, 1);
    CHECK_EQ(heap.top().vertex, 0);
    CHECK_EQ(heap.pop().vertex, 0);
    CHECK(heap.empty());
    bool threw = false;
    try { heap.pop(); } catch (const std::out_of_range&) { threw = true; }
    CHECK(threw);
}

void vertexHeapSortsRandomInput() {
    std::mt19937 random(12345);
    std::uniform_int_distribution<int> costs(0, 50);   // many duplicates on purpose
    VertexMinHeap heap;
    std::vector<std::pair<double, int>> expected;
    for (int vertex = 0; vertex < 400; ++vertex) {
        const double cost = costs(random);
        heap.push(cost, vertex);
        expected.emplace_back(cost, vertex);
        CHECK(heap.isValidHeap());
    }
    std::sort(expected.begin(), expected.end());
    for (const auto& item : expected) {
        const HeapEntry entry = heap.pop();
        CHECK(near(entry.cost, item.first) && entry.vertex == item.second);
    }
    CHECK(heap.empty());
}

// ---------------------------------------------------------------- traffic routing
void clearTrafficEqualsPlainShortestPath() {
    const Graph graph = makeDiamond();
    const TrafficMap clear(graph.roadCount(), TrafficLevel::Clear);
    const PathResult plain = shortestPath(graph, graph.indexOf("S"), graph.indexOf("T"));
    const PathResult withTraffic = findPath(graph, graph.indexOf("S"), graph.indexOf("T"), &clear, nullptr);
    CHECK(plain.reachable && withTraffic.reachable);
    CHECK(near(plain.distanceKm, 2.0) && near(withTraffic.distanceKm, 2.0));
    CHECK(near(withTraffic.costKm, withTraffic.distanceKm));
    CHECK(idsOf(graph, withTraffic.path) == (std::vector<std::string>{"S", "M", "T"}));
    CHECK_EQ(withTraffic.edgeIds.size(), static_cast<std::size_t>(2));
}

void heavyTrafficMakesALongerRouteTheFastest() {
    const Graph graph = makeDiamond();
    TrafficMap traffic(graph.roadCount(), TrafficLevel::Clear);
    traffic[0] = TrafficLevel::Heavy;   // S-M becomes 1 * 2.5 = 2.5, so S-M-T costs 3.5 > 3.0
    const PathResult path = findPath(graph, graph.indexOf("S"), graph.indexOf("T"), &traffic, nullptr);
    CHECK(path.reachable);
    CHECK(idsOf(graph, path.path) == (std::vector<std::string>{"S", "X", "T"}));
    CHECK(near(path.distanceKm, 3.0));   // physical length of the detour
    CHECK(near(path.costKm, 3.0));
}

void moderateTrafficMultipliesCost() {
    const Graph graph = makeDiamond();
    TrafficMap traffic(graph.roadCount(), TrafficLevel::Clear);
    traffic[0] = TrafficLevel::Moderate;  // S-M-T: 1.5 + 1 = 2.5 still beats 3.0
    const PathResult path = findPath(graph, graph.indexOf("S"), graph.indexOf("T"), &traffic, nullptr);
    CHECK(idsOf(graph, path.path) == (std::vector<std::string>{"S", "M", "T"}));
    CHECK(near(path.costKm, 2.5));
    CHECK(near(path.distanceKm, 2.0));
}

void blockedRoadsAreNeverUsedAndCanMakeATargetUnreachable() {
    const Graph graph = makeDiamond();
    TrafficMap traffic(graph.roadCount(), TrafficLevel::Clear);
    traffic[1] = TrafficLevel::Blocked;   // M-T blocked
    PathResult path = findPath(graph, graph.indexOf("S"), graph.indexOf("T"), &traffic, nullptr);
    CHECK(path.reachable);
    CHECK(idsOf(graph, path.path) == (std::vector<std::string>{"S", "X", "T"}));

    traffic[3] = TrafficLevel::Blocked;   // X-T blocked too: T is cut off
    path = findPath(graph, graph.indexOf("S"), graph.indexOf("T"), &traffic, nullptr);
    CHECK(!path.reachable);
    CHECK(path.path.empty());
    // the same graph WITHOUT traffic still reaches T
    CHECK(shortestPath(graph, graph.indexOf("S"), graph.indexOf("T")).reachable);
}

// ---------------------------------------------------------------- the trace
void traceRecordsWhatDijkstraReallyDid() {
    const Graph graph = makeDiamond();
    DijkstraTrace trace;
    const PathResult path = findPath(graph, graph.indexOf("S"), graph.indexOf("T"), nullptr, &trace);
    CHECK(path.reachable);
    CHECK_EQ(trace.source, graph.indexOf("S"));
    CHECK_EQ(trace.target, graph.indexOf("T"));
    CHECK(!trace.events.empty());
    CHECK(trace.events.front().type == TraceEventType::Start);
    CHECK(trace.events.back().type == TraceEventType::Finish);
    CHECK(near(trace.events.back().costAfter, path.costKm));

    // visited vertices come out in non-decreasing cost order, each only once, ending at T
    double lastCost = -1.0;
    std::vector<int> visited;
    int relaxCount = 0;
    for (const TraceEvent& event : trace.events) {
        if (event.type == TraceEventType::Visit) {
            CHECK(event.costAfter >= lastCost);
            lastCost = event.costAfter;
            CHECK(std::find(visited.begin(), visited.end(), event.vertex) == visited.end());
            visited.push_back(event.vertex);
        }
        if (event.type == TraceEventType::Relax) {
            ++relaxCount;
            CHECK(event.costAfter < event.costBefore);   // a relaxation always IMPROVES the cost
        }
        if (event.type == TraceEventType::Reject) CHECK(event.costAfter >= event.costBefore);
    }
    CHECK_EQ(visited.front(), graph.indexOf("S"));
    CHECK_EQ(visited.back(), graph.indexOf("T"));
    CHECK(relaxCount >= 3);
}

void traceShowsBlockedRoads() {
    const Graph graph = makeDiamond();
    TrafficMap traffic(graph.roadCount(), TrafficLevel::Clear);
    traffic[0] = TrafficLevel::Blocked;
    DijkstraTrace trace;
    findPath(graph, graph.indexOf("S"), graph.indexOf("T"), &traffic, &trace);
    int blocked = 0;
    for (const TraceEvent& event : trace.events) {
        if (event.type == TraceEventType::Blocked) { ++blocked; CHECK_EQ(event.edgeId, 0); }
    }
    CHECK(blocked >= 1);
}

void traceOfAnInvalidOrUnreachableRouteIsSafe() {
    const Graph graph = makeDiamond();
    DijkstraTrace trace;
    CHECK(!findPath(graph, -1, 2, nullptr, &trace).reachable);
    CHECK(trace.events.empty());
    TrafficMap traffic(graph.roadCount(), TrafficLevel::Blocked);
    CHECK(!findPath(graph, graph.indexOf("S"), graph.indexOf("T"), &traffic, &trace).reachable);
    CHECK(trace.events.back().type == TraceEventType::Finish);
}

// ---------------------------------------------------------------- dispatch with traffic
//   A --2-- P --3-- B     P = pickup,  A and B = ambulance bases,  P --1-- H (hospital)
Graph makeDispatchGraph() {
    Graph graph;
    for (const char* id : {"A", "B", "P", "H", "Q"}) CHECK(graph.addVertex(id, std::string("Place ") + id).ok);
    CHECK(graph.addRoad("A", "P", 2.0).ok);   // road 0
    CHECK(graph.addRoad("B", "P", 3.0).ok);   // road 1
    CHECK(graph.addRoad("P", "H", 1.0).ok);   // road 2
    CHECK(graph.addRoad("P", "Q", 4.0).ok);   // road 3 (a second pickup area)
    return graph;
}

Ambulance amb(const std::string& id, const std::string& base) {
    Ambulance a; a.id = id; a.name = id; a.baseLocationId = base; return a;
}

DispatchManager makeDispatch(std::vector<Ambulance> ambulances) {
    DispatchManager manager;
    Hospital hospital; hospital.id = "H1"; hospital.name = "Hospital"; hospital.locationId = "H";
    CHECK(manager.initialize(makeDispatchGraph(), std::move(ambulances), {hospital}, 30.0).ok);
    manager.setNonPickupLocations({"A", "B", "H"});
    return manager;
}

Emergency registerAt(DispatchManager& manager, const std::string& location) {
    Emergency created;
    CHECK(manager.registerEmergency(location, "test", Priority::High, created).ok);
    return created;
}

void clearTrafficPicksTheClosestAmbulance() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A"), amb("AMB-02", "B")});
    registerAt(manager, "P");
    Recommendation rec;
    CHECK(manager.recommend("", rec).ok);
    CHECK(rec.found);
    CHECK_EQ(rec.recommended.ambulanceId, std::string("AMB-01"));
    CHECK(near(rec.recommended.estimatedMinutes, 4.0));   // 2 km at 30 km/h
    CHECK(!rec.trafficChangedWinner);
    CHECK(!rec.trace.events.empty());
    CHECK(!rec.explanation.empty());
}

void heavyTrafficChangesTheSelectedAmbulance() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A"), amb("AMB-02", "B")});
    registerAt(manager, "P");
    CHECK(manager.setTrafficBetween("A", "P", TrafficLevel::Heavy).ok);   // 2 km * 2.5 = 5 > 3
    Recommendation rec;
    CHECK(manager.recommend("", rec).ok);
    CHECK_EQ(rec.recommended.ambulanceId, std::string("AMB-02"));
    CHECK_EQ(rec.closestByDistanceId, std::string("AMB-01"));
    CHECK(rec.trafficChangedWinner);
    CHECK(near(rec.recommended.estimatedMinutes, 6.0));   // 3 km at 30 km/h
    CHECK_EQ(rec.candidates.size(), static_cast<std::size_t>(2));
    CHECK(near(rec.candidates[1].estimatedMinutes, 10.0));
    CHECK(rec.explanation.find("AMB-01") != std::string::npos);   // names the closer ambulance

    // reset the traffic -> the answer is recalculated and AMB-01 wins again
    manager.resetTraffic();
    CHECK(manager.recommend("", rec).ok);
    CHECK_EQ(rec.recommended.ambulanceId, std::string("AMB-01"));
}

void blockedRoadExcludesAnAmbulanceWithAClearReason() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A"), amb("AMB-02", "B")});
    registerAt(manager, "P");
    CHECK(manager.setTrafficBetween("A", "P", TrafficLevel::Blocked).ok);
    Recommendation rec;
    CHECK(manager.recommend("", rec).ok);
    CHECK_EQ(rec.recommended.ambulanceId, std::string("AMB-02"));
    CHECK_EQ(rec.excluded.size(), static_cast<std::size_t>(1));
    CHECK_EQ(rec.excluded[0].ambulanceId, std::string("AMB-01"));
    CHECK_EQ(rec.excluded[0].reason, std::string(kExcludedBlocked));

    CHECK(manager.setTrafficBetween("B", "P", TrafficLevel::Blocked).ok);   // now nobody can arrive
    CHECK(manager.recommend("", rec).ok);
    CHECK(!rec.found);
    CHECK_EQ(rec.excluded.size(), static_cast<std::size_t>(2));
    // confirming an ambulance whose only route is blocked is refused
    Emergency updated;
    const OpResult refused = manager.confirmAssignment("EM-0001", "AMB-01", updated);
    CHECK(!refused.ok && refused.code == errors::kAmbulanceUnreachable);
}

void tieBreakUsesDistanceThenAmbulanceId() {
    // 1) equal ETA AND equal distance -> the lowest ambulance id wins
    {
        DispatchManager manager = makeDispatch({amb("AMB-02", "A"), amb("AMB-01", "A")});
        registerAt(manager, "P");
        Recommendation rec;
        CHECK(manager.recommend("", rec).ok);
        CHECK_EQ(rec.recommended.ambulanceId, std::string("AMB-01"));
        CHECK_EQ(rec.tieBreak, std::string("ambulanceId"));
    }
    // 2) equal ETA but different distance -> the shorter route wins even with a higher id
    {
        DispatchManager manager = makeDispatch({amb("AMB-09", "A"), amb("AMB-01", "B")});
        registerAt(manager, "P");
        CHECK(manager.setTrafficBetween("A", "P", TrafficLevel::Moderate).ok);   // 2 * 1.5 = 3 = B's 3 * 1.0
        Recommendation rec;
        CHECK(manager.recommend("", rec).ok);
        CHECK_EQ(rec.recommended.ambulanceId, std::string("AMB-09"));   // 2 km beats 3 km
        CHECK_EQ(rec.tieBreak, std::string("distance"));
        CHECK(near(rec.candidates[0].estimatedMinutes, rec.candidates[1].estimatedMinutes));
    }
}

void busyAmbulancesAreStillExcludedWithTraffic() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A"), amb("AMB-02", "B")});
    registerAt(manager, "P");
    registerAt(manager, "Q");
    Emergency updated;
    CHECK(manager.confirmAssignment("EM-0001", "AMB-01", updated).ok);
    Recommendation rec;
    CHECK(manager.recommend("", rec).ok);
    CHECK_EQ(rec.recommended.ambulanceId, std::string("AMB-02"));
    CHECK_EQ(rec.excluded[0].reason, std::string(kExcludedBusy));
}

void hospitalsAndBasesCanNotBePickupAreas() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    Emergency created;
    CHECK(manager.registerEmergency("H", "x", Priority::Low, created).code == errors::kInvalidPickup);
    CHECK(manager.registerEmergency("A", "x", Priority::Low, created).code == errors::kInvalidPickup);
    CHECK(manager.registerEmergency("P", "x", Priority::Low, created).ok);
    CHECK(manager.allEmergencies().size() == 1);
}

void trafficPresetsAndValidation() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    CHECK(manager.applyTrafficPreset("heavy").ok);
    CHECK(manager.trafficOnRoad(0) == TrafficLevel::Heavy);
    CHECK(manager.applyTrafficPreset("rush_hour").ok);
    CHECK(manager.trafficOnRoad(0) == TrafficLevel::Heavy);     // pattern: road 0 Heavy
    CHECK(manager.trafficOnRoad(1) == TrafficLevel::Moderate);  // road 1 Moderate
    CHECK(manager.trafficOnRoad(2) == TrafficLevel::Clear);     // road 2 Clear
    const DashboardStats stats = manager.stats();
    CHECK_EQ(stats.roadsHeavy, 1);
    CHECK_EQ(stats.roadsModerate, 2);
    CHECK(!manager.applyTrafficPreset("nonsense").ok);
    CHECK(manager.setTraffic(99, TrafficLevel::Heavy).code == errors::kRoadNotFound);
    CHECK(manager.setTraffic(-1, TrafficLevel::Heavy).code == errors::kRoadNotFound);
    CHECK(manager.setTraffic(0, static_cast<TrafficLevel>(9)).code == errors::kInvalidTraffic);
    CHECK(manager.setTrafficBetween("A", "Q", TrafficLevel::Heavy).code == errors::kRoadNotFound);
    CHECK(manager.applyTrafficPreset("clear").ok);
    CHECK(manager.trafficOnRoad(0) == TrafficLevel::Clear);
}

// ---------------------------------------------------------------- trip lifecycle
void tripProgressesWithTimeAndCompletesAutomatically() {
    long long fakeNow = 1000000;
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    manager.setClock([&fakeNow]() { return fakeNow; });
    CHECK(manager.setTimeScale(60.0).ok);   // 1 real second = 1 simulated minute

    const Emergency created = registerAt(manager, "P");
    CHECK_EQ(created.createdAt, 1000000LL);
    Emergency updated;
    fakeNow += 5;
    CHECK(manager.confirmAssignment(created.id, "AMB-01", updated).ok);
    CHECK_EQ(updated.dispatchedAt, 1000005LL);
    CHECK(near(updated.ambulanceEtaMinutes, 4.0));        // A-P 2 km
    CHECK(manager.selectHospital(created.id, "H1", updated).ok);
    CHECK(near(updated.hospitalEtaMinutes, 2.0));         // P-H 1 km
    CHECK_EQ(manager.tripProgress(updated).phase, std::string("NotStarted"));

    fakeNow += 5;
    CHECK(manager.updateStatus(created.id, EmergencyStatus::EnRoute, updated).ok);
    CHECK_EQ(updated.tripStartedAt, fakeNow);

    // Trip = 4 min to the pickup + 0.5 min pickup stop + 2 min to the hospital = 6.5 simulated minutes.
    fakeNow += 2;   // 2 simulated minutes
    TripProgress progress = manager.tripProgress(*manager.findEmergency(created.id));
    CHECK_EQ(progress.phase, std::string("ToIncident"));
    CHECK(near(progress.percent, 100.0 * 2.0 / 6.5));
    CHECK_EQ(manager.advanceTrips(), 0);
    CHECK(manager.findAmbulance("AMB-01")->status == AmbulanceStatus::Busy);

    fakeNow += 2;   // 4 minutes: the ambulance has reached the emergency and is picking up the patient
    progress = manager.tripProgress(*manager.findEmergency(created.id));
    CHECK_EQ(progress.phase, std::string("AtIncident"));
    CHECK_EQ(manager.advanceTrips(), 0);

    fakeNow += 1;   // 5 minutes: heading for the hospital
    progress = manager.tripProgress(*manager.findEmergency(created.id));
    CHECK_EQ(progress.phase, std::string("ToHospital"));
    CHECK(near(progress.remainingMinutes, 1.5));
    CHECK_EQ(manager.advanceTrips(), 0);

    fakeNow += 2;   // 7 minutes: the trip is over
    CHECK_EQ(manager.advanceTrips(), 1);
    const Emergency* done = manager.findEmergency(created.id);
    CHECK(done->status == EmergencyStatus::Completed);
    CHECK_EQ(done->completedAt, fakeNow);
    CHECK(manager.findAmbulance("AMB-01")->status == AmbulanceStatus::Available);
    CHECK_EQ(manager.advanceTrips(), 0);   // nothing more to do
}

void clockGoingBackwardsNeverBreaksATrip() {
    long long fakeNow = 5000;
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    manager.setClock([&fakeNow]() { return fakeNow; });
    const Emergency created = registerAt(manager, "P");
    Emergency updated;
    CHECK(manager.confirmAssignment(created.id, "AMB-01", updated).ok);
    CHECK(manager.selectHospital(created.id, "H1", updated).ok);
    CHECK(manager.updateStatus(created.id, EmergencyStatus::EnRoute, updated).ok);
    fakeNow -= 100;
    const TripProgress progress = manager.tripProgress(*manager.findEmergency(created.id));
    CHECK(progress.percent >= 0.0 && progress.elapsedMinutes >= 0.0);
    CHECK_EQ(manager.advanceTrips(), 0);
}

void timeScaleIsValidated() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    CHECK(manager.setTimeScale(30.0).ok);
    CHECK(near(manager.timeScale(), 30.0));
    CHECK(!manager.setTimeScale(0.0).ok);
    CHECK(!manager.setTimeScale(-3.0).ok);
    CHECK(!manager.setTimeScale(100000.0).ok);
    CHECK(!manager.setTimeScale(std::nan("")).ok);
    CHECK(near(manager.timeScale(), 30.0));   // unchanged after the refusals
}

// ---------------------------------------------------------------- state export / import
void trafficAndTripTimesSurviveExportImport() {
    long long fakeNow = 777;
    DispatchManager first = makeDispatch({amb("AMB-01", "A"), amb("AMB-02", "B")});
    first.setClock([&fakeNow]() { return fakeNow; });
    CHECK(first.setTimeScale(45.0).ok);
    registerAt(first, "P");
    CHECK(first.setTrafficBetween("A", "P", TrafficLevel::Heavy).ok);
    CHECK(first.setTrafficBetween("B", "P", TrafficLevel::Blocked).ok);
    Emergency updated;
    CHECK(first.confirmAssignment("EM-0001", "AMB-01", updated).ok);
    const StateSnapshot snapshot = first.exportState();
    CHECK_EQ(snapshot.traffic.size(), static_cast<std::size_t>(2));

    DispatchManager second = makeDispatch({amb("AMB-01", "A"), amb("AMB-02", "B")});
    CHECK(second.importState(snapshot).ok);
    CHECK(second.trafficOnRoad(0) == TrafficLevel::Heavy);
    CHECK(second.trafficOnRoad(1) == TrafficLevel::Blocked);
    CHECK(near(second.timeScale(), 45.0));
    const Emergency* restored = second.findEmergency("EM-0001");
    CHECK(restored != nullptr);
    CHECK_EQ(restored->dispatchedAt, 777LL);
    CHECK(near(restored->ambulanceEtaMinutes, updated.ambulanceEtaMinutes));
}

void importRejectsBadTrafficAndChangesNothing() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    CHECK(manager.setTraffic(0, TrafficLevel::Moderate).ok);
    StateSnapshot bad;
    bad.traffic.push_back(TrafficEntry{"A", "Q", TrafficLevel::Heavy});   // there is no A-Q road
    CHECK(manager.importState(bad).code == errors::kInconsistentData);
    CHECK(manager.trafficOnRoad(0) == TrafficLevel::Moderate);            // untouched

    StateSnapshot badSpeed;
    badSpeed.timeScale = 0.0;
    CHECK(manager.importState(badSpeed).code == errors::kInconsistentData);
}

void resetStateAlsoClearsTraffic() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    CHECK(manager.applyTrafficPreset("heavy").ok);
    manager.resetState();
    CHECK(manager.trafficOnRoad(0) == TrafficLevel::Clear);
    CHECK_EQ(manager.stats().roadsHeavy, 0);
}

// ---------------------------------------------------------------- trace through the manager
void managerTraceMatchesRoute() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    RouteTrace trace;
    CHECK(manager.dijkstraTrace("A", "H", trace).ok);
    CHECK(trace.reachable);
    CHECK(near(trace.distanceKm, 3.0));
    CHECK(trace.routeLocationIds == (std::vector<std::string>{"A", "P", "H"}));
    CHECK_EQ(trace.segments.size(), static_cast<std::size_t>(2));
    CHECK(!trace.trace.events.empty());
    CHECK(manager.dijkstraTrace("A", "NOPE", trace).code == errors::kUnknownLocation);
    CHECK(manager.dijkstraTrace("NOPE", "A", trace).code == errors::kUnknownLocation);
}

// ---------------------------------------------------------------- the journey (position + clock)
//   A --1-- X --1-- P --1-- Y --1-- H      speed 60 km/h: 1 km = 1 minute
//   ambulance leg A-X-P = 2 min, pickup stop 0.5 min, hospital leg P-Y-H = 2 min, total 4.5 min
struct JourneyFixture {
    long long fakeNow = 2000000;
    DispatchManager manager;
    std::string id;
};

void startJourney(JourneyFixture& f) {
    Graph graph;
    for (const char* v : {"A", "X", "P", "Y", "H"}) CHECK(graph.addVertex(v, std::string("Node ") + v).ok);
    CHECK(graph.addRoad("A", "X", 1.0).ok);
    CHECK(graph.addRoad("X", "P", 1.0).ok);
    CHECK(graph.addRoad("P", "Y", 1.0).ok);
    CHECK(graph.addRoad("Y", "H", 1.0).ok);
    Hospital hospital; hospital.id = "H1"; hospital.name = "Hospital"; hospital.locationId = "H";
    CHECK(f.manager.initialize(std::move(graph), {amb("AMB-01", "A")}, {hospital}, 60.0).ok);
    f.manager.setNonPickupLocations({"A", "H"});
    f.manager.setClock([&f]() { return f.fakeNow; });
    CHECK(f.manager.setTimeScale(30.0).ok);   // 1 real second = 0.5 simulated minutes
    f.id = registerAt(f.manager, "P").id;
    Emergency updated;
    CHECK(f.manager.confirmAssignment(f.id, "AMB-01", updated).ok);
    CHECK(f.manager.selectHospital(f.id, "H1", updated).ok);
    CHECK(f.manager.updateStatus(f.id, EmergencyStatus::EnRoute, updated).ok);
}

TripProgress progressOf(JourneyFixture& f) { return f.manager.tripProgress(*f.manager.findEmergency(f.id)); }

void ambulanceDrivesThroughEveryNodeOfBothRoutes() {
    JourneyFixture f;
    startJourney(f);
    TripProgress p = progressOf(f);                       // start: standing at the base
    CHECK_EQ(p.phase, std::string("ToIncident"));
    CHECK_EQ(p.position.leg, std::string("ambulance"));
    CHECK_EQ(p.position.atLocationId, std::string("A"));
    CHECK(near(p.position.fraction, 0.0));

    f.fakeNow += 1;                                       // 0.5 min: half way along A-X
    p = progressOf(f);
    CHECK_EQ(p.position.segmentIndex, 0);
    CHECK_EQ(p.position.fromLocationId, std::string("A"));
    CHECK_EQ(p.position.toLocationId, std::string("X"));
    CHECK(near(p.position.fraction, 0.5));

    f.fakeNow += 2;                                       // 1.5 min: half way along X-P (passed node X)
    p = progressOf(f);
    CHECK_EQ(p.position.segmentIndex, 1);
    CHECK_EQ(p.position.fromLocationId, std::string("X"));
    CHECK_EQ(p.position.toLocationId, std::string("P"));
    CHECK(near(p.position.fraction, 0.5));

    f.fakeNow += 1;                                       // 2.0 min: at the emergency, picking up the patient
    p = progressOf(f);
    CHECK_EQ(p.phase, std::string("AtIncident"));
    CHECK_EQ(p.position.leg, std::string("ambulance"));
    CHECK_EQ(p.position.atLocationId, std::string("P"));
    CHECK(near(p.position.fraction, 1.0));

    f.fakeNow += 1;                                       // 2.5 min: leaves for the hospital (SAME marker, 2nd route)
    p = progressOf(f);
    CHECK_EQ(p.phase, std::string("ToHospital"));
    CHECK_EQ(p.position.leg, std::string("hospital"));
    CHECK_EQ(p.position.fromLocationId, std::string("P"));
    CHECK_EQ(p.position.toLocationId, std::string("Y"));
    CHECK(near(p.position.fraction, 0.0));

    f.fakeNow += 3;                                       // 4.0 min: half way along Y-H
    p = progressOf(f);
    CHECK_EQ(p.position.segmentIndex, 1);
    CHECK_EQ(p.position.toLocationId, std::string("H"));
    CHECK(near(p.position.fraction, 0.5));

    f.fakeNow += 1;                                       // 4.5 min: delivered
    CHECK_EQ(f.manager.advanceTrips(), 1);
    p = progressOf(f);
    CHECK_EQ(p.phase, std::string("Completed"));
    CHECK_EQ(p.position.atLocationId, std::string("H"));
    CHECK(f.manager.findAmbulance("AMB-01")->status == AmbulanceStatus::Available);
}

void changingSpeedKeepsThePositionAndMovesFasterAfterwards() {
    JourneyFixture f;
    startJourney(f);
    f.fakeNow += 1;                                       // 0.5 min at 0.5 min/s
    const double before = progressOf(f).elapsedMinutes;
    CHECK(f.manager.setTimeScale(120.0).ok);              // 4x faster (2 simulated minutes per second)
    CHECK(near(progressOf(f).elapsedMinutes, before));    // no jump at the moment of the change
    f.fakeNow += 1;
    CHECK(near(progressOf(f).elapsedMinutes, before + 2.0));   // 1 s now covers 2 minutes instead of 0.5
    CHECK(f.manager.setTimeScale(1.0).ok);                // slow down again: still no jump
    const double slowStart = progressOf(f).elapsedMinutes;
    f.fakeNow += 60;
    CHECK(near(progressOf(f).elapsedMinutes, std::min(slowStart + 1.0, 4.5)));
}

void pauseStopsTheAmbulanceAndResumeContinuesFromTheSamePlace() {
    JourneyFixture f;
    startJourney(f);
    f.fakeNow += 1;
    f.manager.pauseSimulation();
    CHECK(f.manager.paused());
    const TripProgress frozen = progressOf(f);
    CHECK(frozen.paused);
    f.fakeNow += 500;                                     // a long time passes while paused
    const TripProgress later = progressOf(f);
    CHECK(near(later.elapsedMinutes, frozen.elapsedMinutes));
    CHECK(near(later.position.fraction, frozen.position.fraction));
    CHECK_EQ(later.position.segmentIndex, frozen.position.segmentIndex);
    CHECK_EQ(f.manager.advanceTrips(), 0);                // a paused trip never completes
    f.manager.pauseSimulation();                          // pausing twice changes nothing
    CHECK(near(progressOf(f).elapsedMinutes, frozen.elapsedMinutes));

    f.manager.resumeSimulation();
    CHECK(!f.manager.paused());
    CHECK(near(progressOf(f).elapsedMinutes, frozen.elapsedMinutes));   // resumes exactly where it stopped
    f.fakeNow += 2;                                       // 2 s at 0.5 min/s
    CHECK(near(progressOf(f).elapsedMinutes, frozen.elapsedMinutes + 1.0));
    f.manager.resumeSimulation();                         // resuming twice changes nothing
    CHECK(near(progressOf(f).elapsedMinutes, frozen.elapsedMinutes + 1.0));
}

void pausedStateAndPositionSurviveExportImport() {
    JourneyFixture f;
    startJourney(f);
    f.fakeNow += 3;
    f.manager.pauseSimulation();
    const double elapsed = progressOf(f).elapsedMinutes;
    const StateSnapshot snapshot = f.manager.exportState();
    CHECK(snapshot.paused);

    JourneyFixture g;                                      // a second manager = a restarted server, 1 hour later
    startJourney(g);
    g.fakeNow += 3600;
    CHECK(g.manager.importState(snapshot).ok);
    CHECK(g.manager.paused());
    const Emergency* restored = g.manager.findEmergency("EM-0001");
    CHECK(restored != nullptr);
    CHECK(near(g.manager.tripProgress(*restored).elapsedMinutes, elapsed));   // paused: the hour did not count
    CHECK(!restored->ambulanceLegMinutes.empty());
    g.manager.resumeSimulation();
    g.fakeNow += 2;
    CHECK(near(g.manager.tripProgress(*restored).elapsedMinutes, elapsed + 1.0));
}

void aRunningClockCatchesUpAfterARestart() {
    JourneyFixture f;
    startJourney(f);
    f.fakeNow += 1;
    const StateSnapshot snapshot = f.manager.exportState();
    const double elapsed = progressOf(f).elapsedMinutes;

    JourneyFixture g;
    startJourney(g);
    g.fakeNow = f.fakeNow + 2;                             // the server was off for 2 s
    CHECK(g.manager.importState(snapshot).ok);
    const Emergency* restored = g.manager.findEmergency("EM-0001");
    CHECK(near(g.manager.tripProgress(*restored).elapsedMinutes, elapsed + 1.0));
}

void resetPutsEverythingBackToTheStart() {
    JourneyFixture f;
    startJourney(f);
    f.fakeNow += 3;
    f.manager.pauseSimulation();
    f.manager.resetState();
    CHECK(!f.manager.paused());
    CHECK(near(f.manager.simulationMinutes(), 0.0));
    CHECK(f.manager.allEmergencies().empty());
    CHECK(f.manager.findAmbulance("AMB-01")->status == AmbulanceStatus::Available);
    f.fakeNow += 2;                                        // the clock is running again after a reset
    CHECK(near(f.manager.simulationMinutes(), 1.0));
}

void positionBeforeAndWithoutATrip() {
    DispatchManager manager = makeDispatch({amb("AMB-01", "A")});
    Emergency updated;
    // Pending emergencies have no position at all
    const Emergency pending = registerAt(manager, "P");
    CHECK(manager.tripProgress(pending).position.leg.empty());
    CHECK(manager.tripProgress(pending).phase.empty());
    // Assigned: standing at the base
    CHECK(manager.confirmAssignment(pending.id, "AMB-01", updated).ok);
    const TripProgress assigned = manager.tripProgress(*manager.findEmergency(pending.id));
    CHECK_EQ(assigned.phase, std::string("NotStarted"));
    CHECK_EQ(assigned.position.atLocationId, std::string("A"));
}

}  // namespace

void runTrafficTests() {
    RUN_TEST(trafficLevelsConvertAndHaveMultipliers);
    RUN_TEST(vertexHeapReturnsSmallestFirstAndBreaksTiesByVertex);
    RUN_TEST(vertexHeapSortsRandomInput);
    RUN_TEST(clearTrafficEqualsPlainShortestPath);
    RUN_TEST(heavyTrafficMakesALongerRouteTheFastest);
    RUN_TEST(moderateTrafficMultipliesCost);
    RUN_TEST(blockedRoadsAreNeverUsedAndCanMakeATargetUnreachable);
    RUN_TEST(traceRecordsWhatDijkstraReallyDid);
    RUN_TEST(traceShowsBlockedRoads);
    RUN_TEST(traceOfAnInvalidOrUnreachableRouteIsSafe);
    RUN_TEST(clearTrafficPicksTheClosestAmbulance);
    RUN_TEST(heavyTrafficChangesTheSelectedAmbulance);
    RUN_TEST(blockedRoadExcludesAnAmbulanceWithAClearReason);
    RUN_TEST(tieBreakUsesDistanceThenAmbulanceId);
    RUN_TEST(busyAmbulancesAreStillExcludedWithTraffic);
    RUN_TEST(hospitalsAndBasesCanNotBePickupAreas);
    RUN_TEST(trafficPresetsAndValidation);
    RUN_TEST(tripProgressesWithTimeAndCompletesAutomatically);
    RUN_TEST(clockGoingBackwardsNeverBreaksATrip);
    RUN_TEST(timeScaleIsValidated);
    RUN_TEST(trafficAndTripTimesSurviveExportImport);
    RUN_TEST(importRejectsBadTrafficAndChangesNothing);
    RUN_TEST(resetStateAlsoClearsTraffic);
    RUN_TEST(managerTraceMatchesRoute);
    RUN_TEST(ambulanceDrivesThroughEveryNodeOfBothRoutes);
    RUN_TEST(changingSpeedKeepsThePositionAndMovesFasterAfterwards);
    RUN_TEST(pauseStopsTheAmbulanceAndResumeContinuesFromTheSamePlace);
    RUN_TEST(pausedStateAndPositionSurviveExportImport);
    RUN_TEST(aRunningClockCatchesUpAfterARestart);
    RUN_TEST(resetPutsEverythingBackToTheStart);
    RUN_TEST(positionBeforeAndWithoutATrip);
}
