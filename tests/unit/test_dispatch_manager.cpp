// test_dispatch_manager.cpp - tests for the dispatch rules
#include <cmath>
#include <string>
#include <vector>

#include "TestHelper.h"
#include "resq/services/DispatchManager.h"

using namespace resq;

namespace {

// ---- Synthetic test network (data used ONLY by the tests) ------------------
//   A --2-- B --3-- C --1-- D --4-- E --2-- F       G (isolated)
//   |_______10_______|       B ---------20--------- E
// Ambulances: AMB-01 at A, AMB-02 at C, AMB-03 at F, AMB-04 at G (isolated)
// Hospitals:  H1 at B, H2 at E, H3 at G (isolated)
// For an emergency at D the road distances are:
//   AMB-01: 6 (A-B-C-D)   AMB-02: 1 (C-D)   AMB-03: 6 (F-E-D)   AMB-04: unreachable
const double kSpeedKmh = 30.0;

Graph makeNetwork() {
    Graph graph;
    for (const char* id : {"A", "B", "C", "D", "E", "F", "G"}) {
        CHECK(graph.addVertex(id, std::string("Place ") + id).ok);
    }
    CHECK(graph.addRoad("A", "B", 2.0).ok);
    CHECK(graph.addRoad("B", "C", 3.0).ok);
    CHECK(graph.addRoad("A", "C", 10.0).ok);
    CHECK(graph.addRoad("C", "D", 1.0).ok);
    CHECK(graph.addRoad("D", "E", 4.0).ok);
    CHECK(graph.addRoad("B", "E", 20.0).ok);
    CHECK(graph.addRoad("E", "F", 2.0).ok);
    return graph;
}

Ambulance makeAmbulance(const std::string& id, const std::string& base) {
    Ambulance ambulance;
    ambulance.id = id;
    ambulance.name = "Ambulance " + id;
    ambulance.baseLocationId = base;
    return ambulance;
}

Hospital makeHospital(const std::string& id, const std::string& location) {
    Hospital hospital;
    hospital.id = id;
    hospital.name = "Hospital " + id;
    hospital.locationId = location;
    return hospital;
}

std::vector<Ambulance> allAmbulances() {
    return {makeAmbulance("AMB-01", "A"), makeAmbulance("AMB-02", "C"),
            makeAmbulance("AMB-03", "F"), makeAmbulance("AMB-04", "G")};
}

std::vector<Hospital> allHospitals() {
    return {makeHospital("H1", "B"), makeHospital("H2", "E"), makeHospital("H3", "G")};
}

DispatchManager makeManager(std::vector<Ambulance> ambulances) {
    DispatchManager manager;
    const OpResult result = manager.initialize(makeNetwork(), std::move(ambulances), allHospitals(), kSpeedKmh);
    CHECK(result.ok);
    return manager;
}

DispatchManager makeManager() { return makeManager(allAmbulances()); }

bool failedWith(const OpResult& result, const char* code) {
    return !result.ok && result.code == code;
}

// Registers an emergency that must be accepted and returns it.
Emergency registerOk(DispatchManager& manager, const std::string& location, Priority priority,
                     const std::string& description = "test emergency") {
    Emergency created;
    const OpResult result = manager.registerEmergency(location, description, priority, created);
    CHECK(result.ok);
    return created;
}

bool nearlyEqual(double a, double b) { return std::fabs(a - b) < 1e-9; }

// ---- initialize ------------------------------------------------------------

void initializeRejectsInvalidConfiguration() {
    DispatchManager manager;
    CHECK(failedWith(manager.initialize(makeNetwork(), {makeAmbulance("X", "NOPE")}, allHospitals(), kSpeedKmh),
                     errors::kUnknownLocation));
    CHECK(failedWith(manager.initialize(makeNetwork(), {makeAmbulance("X", "A"), makeAmbulance("X", "B")},
                                        allHospitals(), kSpeedKmh), errors::kDuplicateId));
    CHECK(failedWith(manager.initialize(makeNetwork(), {makeAmbulance("", "A")}, allHospitals(), kSpeedKmh),
                     errors::kInvalidField));
    CHECK(failedWith(manager.initialize(makeNetwork(), allAmbulances(), {makeHospital("H", "NOPE")}, kSpeedKmh),
                     errors::kUnknownLocation));
    CHECK(failedWith(manager.initialize(makeNetwork(), allAmbulances(), allHospitals(), 0.0),
                     errors::kInvalidField));
    CHECK(failedWith(manager.initialize(makeNetwork(), allAmbulances(), allHospitals(), -5.0),
                     errors::kInvalidField));
}

// ---- registering emergencies ------------------------------------------------

void registerRejectsUnknownLocationInvalidPriorityAndBadDescription() {
    DispatchManager manager = makeManager();
    Emergency created;
    CHECK(failedWith(manager.registerEmergency("NOWHERE", "x", Priority::High, created), errors::kUnknownLocation));
    CHECK(failedWith(manager.registerEmergency("A", "x", static_cast<Priority>(99), created), errors::kInvalidPriority));
    CHECK(failedWith(manager.registerEmergency("A", "x", Priority::High, created, "Unknown"), errors::kInvalidField));
    CHECK(failedWith(manager.registerEmergency("A", "", Priority::High, created), errors::kInvalidField));
    CHECK(failedWith(manager.registerEmergency("A", "   \t ", Priority::High, created), errors::kInvalidField));
    CHECK(failedWith(manager.registerEmergency("A", std::string(kDefaultMaxDescriptionLength + 1, 'x'),
                                               Priority::High, created), errors::kInvalidField));
    CHECK(manager.allEmergencies().empty());           // nothing stored
    CHECK(!manager.nextEmergency().has_value());       // nothing queued
}

void registerAcceptsLongestDescriptionAndTrimsSpaces() {
    DispatchManager manager = makeManager();
    Emergency created;
    CHECK(manager.registerEmergency("A", std::string(kDefaultMaxDescriptionLength, 'x'), Priority::Low, created).ok);
    CHECK(manager.registerEmergency("A", "  padded text \n", Priority::Low, created).ok);
    CHECK_EQ(created.description, std::string("padded text"));
}

void registeredEmergencyIsPendingAndQueued() {
    DispatchManager manager = makeManager();
    const Emergency created = registerOk(manager, "D", Priority::Medium);
    CHECK_EQ(created.id, makeEmergencyId(1));
    CHECK(created.status == EmergencyStatus::Pending);
    CHECK_EQ(manager.nextEmergency()->id, created.id);
    CHECK_EQ(manager.queuePositionOf(created.id), 1);
    CHECK_EQ(manager.queuePositionOf("EM-9999"), 0);
}

void higherPriorityIsNextAndEqualPriorityIsFifo() {
    DispatchManager manager = makeManager();
    const Emergency low = registerOk(manager, "A", Priority::Low);
    const Emergency high1 = registerOk(manager, "B", Priority::High);
    const Emergency high2 = registerOk(manager, "C", Priority::High);
    const std::vector<Emergency> queue = manager.waitingQueue();
    CHECK_EQ(queue.size(), static_cast<std::size_t>(3));
    CHECK_EQ(queue[0].id, high1.id);   // High, arrived first
    CHECK_EQ(queue[1].id, high2.id);   // High, arrived second (FIFO)
    CHECK_EQ(queue[2].id, low.id);
    CHECK_EQ(manager.nextEmergency()->id, high1.id);
}

// ---- recommendation ----------------------------------------------------------

void recommendPicksTheShortestValidDistance() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Recommendation recommendation;
    CHECK(manager.recommend(emergency.id, recommendation).ok);
    CHECK(recommendation.found);
    CHECK_EQ(recommendation.recommended.ambulanceId, std::string("AMB-02"));
    CHECK(nearlyEqual(recommendation.recommended.distanceKm, 1.0));
    CHECK(nearlyEqual(recommendation.recommended.estimatedMinutes, 1.0 / kSpeedKmh * 60.0));
    // route C -> D
    CHECK_EQ(recommendation.recommended.routeLocationIds.size(), static_cast<std::size_t>(2));
    CHECK_EQ(recommendation.recommended.routeLocationIds.front(), std::string("C"));
    CHECK_EQ(recommendation.recommended.routeLocationIds.back(), std::string("D"));
    // Ranked list: AMB-02 (1), AMB-01 (6), AMB-03 (6); AMB-04 unreachable.
    CHECK_EQ(recommendation.candidates.size(), static_cast<std::size_t>(3));
    CHECK_EQ(recommendation.candidates[1].ambulanceId, std::string("AMB-01"));  // tie -> lowest id
    CHECK_EQ(recommendation.candidates[2].ambulanceId, std::string("AMB-03"));
}

void recommendWithoutIdUsesTheNextEmergency() {
    DispatchManager manager = makeManager();
    registerOk(manager, "A", Priority::Low);
    const Emergency high = registerOk(manager, "D", Priority::High);
    Recommendation recommendation;
    CHECK(manager.recommend("", recommendation).ok);
    CHECK_EQ(recommendation.emergencyId, high.id);
}

void recommendExcludesUnreachableAmbulances() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Recommendation recommendation;
    CHECK(manager.recommend(emergency.id, recommendation).ok);
    bool unreachableListed = false;
    for (const ExcludedAmbulance& excluded : recommendation.excluded) {
        if (excluded.ambulanceId == "AMB-04" && excluded.reason == kExcludedUnreachable) unreachableListed = true;
    }
    CHECK(unreachableListed);
    for (const AmbulanceCandidate& candidate : recommendation.candidates) {
        CHECK(candidate.ambulanceId != "AMB-04");   // never a candidate
    }
}

void recommendExcludesBusyAmbulancesAndTiesGoToTheLowestId() {
    DispatchManager manager = makeManager();
    const Emergency first = registerOk(manager, "D", Priority::High);
    const Emergency second = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(manager.confirmAssignment(first.id, "AMB-02", updated).ok);   // AMB-02 now busy

    Recommendation recommendation;
    CHECK(manager.recommend(second.id, recommendation).ok);
    CHECK(recommendation.found);
    CHECK_EQ(recommendation.recommended.ambulanceId, std::string("AMB-01"));  // 6 km tie with AMB-03
    bool busyListed = false;
    for (const ExcludedAmbulance& excluded : recommendation.excluded) {
        if (excluded.ambulanceId == "AMB-02") {
            busyListed = (excluded.reason == kExcludedBusy);
        }
    }
    CHECK(busyListed);
    for (const AmbulanceCandidate& candidate : recommendation.candidates) {
        CHECK(candidate.ambulanceId != "AMB-02");
    }
}

void recommendHandlesNoAmbulanceAvailable() {
    DispatchManager manager = makeManager({makeAmbulance("AMB-01", "A")});
    const Emergency first = registerOk(manager, "D", Priority::High);
    const Emergency second = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(manager.confirmAssignment(first.id, "AMB-01", updated).ok);   // the only ambulance is busy

    Recommendation recommendation;
    CHECK(manager.recommend(second.id, recommendation).ok);   // a valid answer, not an error
    CHECK(!recommendation.found);
    CHECK(recommendation.candidates.empty());
    CHECK_EQ(recommendation.excluded.size(), static_cast<std::size_t>(1));
    CHECK(recommendation.excluded[0].reason == kExcludedBusy);
    CHECK(!recommendation.message.empty());
}

void recommendHandlesNoAmbulanceThatCanReachTheIncident() {
    DispatchManager manager = makeManager({makeAmbulance("AMB-04", "G")});   // only the isolated base
    const Emergency emergency = registerOk(manager, "A", Priority::High);
    Recommendation recommendation;
    CHECK(manager.recommend(emergency.id, recommendation).ok);
    CHECK(!recommendation.found);
    CHECK_EQ(recommendation.excluded.size(), static_cast<std::size_t>(1));
    CHECK(recommendation.excluded[0].reason == kExcludedUnreachable);
}

void recommendWorksWithNoAmbulancesAtAll() {
    DispatchManager manager = makeManager({});
    const Emergency emergency = registerOk(manager, "A", Priority::High);
    Recommendation recommendation;
    CHECK(manager.recommend(emergency.id, recommendation).ok);
    CHECK(!recommendation.found);
}

void ambulanceAlreadyAtTheIncidentHasDistanceZero() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "F", Priority::High);   // AMB-03's base
    Recommendation recommendation;
    CHECK(manager.recommend(emergency.id, recommendation).ok);
    CHECK_EQ(recommendation.recommended.ambulanceId, std::string("AMB-03"));
    CHECK_EQ(recommendation.recommended.distanceKm, 0.0);
}

void recommendRefusesInvalidRequests() {
    DispatchManager manager = makeManager();
    Recommendation recommendation;
    CHECK(failedWith(manager.recommend("", recommendation), errors::kNoPendingEmergency));   // empty queue

    const Emergency low = registerOk(manager, "A", Priority::Low);
    const Emergency high = registerOk(manager, "B", Priority::High);
    CHECK(failedWith(manager.recommend("EM-9999", recommendation), errors::kEmergencyNotFound));
    CHECK(failedWith(manager.recommend(low.id, recommendation), errors::kNotNextInQueue));   // high is first
    CHECK(manager.recommend(high.id, recommendation).ok);
}

void recommendDoesNotChangeAnyState() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Recommendation recommendation;
    CHECK(manager.recommend(emergency.id, recommendation).ok);
    CHECK(manager.findEmergency(emergency.id)->status == EmergencyStatus::Pending);
    CHECK_EQ(manager.stats().ambulancesBusy, 0);
    CHECK_EQ(manager.nextEmergency()->id, emergency.id);
}

// ---- confirming assignments ---------------------------------------------------

void confirmAssignsTheAmbulanceAndAdvancesTheQueue() {
    DispatchManager manager = makeManager();
    const Emergency first = registerOk(manager, "D", Priority::High);
    const Emergency second = registerOk(manager, "A", Priority::Low);

    Emergency updated;
    CHECK(manager.confirmAssignment(first.id, "AMB-02", updated).ok);
    CHECK(updated.status == EmergencyStatus::Assigned);
    CHECK_EQ(updated.assignedAmbulanceId, std::string("AMB-02"));
    CHECK(nearlyEqual(updated.ambulanceDistanceKm, 1.0));
    CHECK_EQ(updated.ambulanceRoute.size(), static_cast<std::size_t>(2));

    CHECK(manager.findAmbulance("AMB-02")->status == AmbulanceStatus::Busy);
    CHECK_EQ(manager.findAmbulance("AMB-02")->currentEmergencyId, first.id);
    CHECK_EQ(manager.nextEmergency()->id, second.id);   // queue moved on
    CHECK_EQ(manager.waitingQueue().size(), static_cast<std::size_t>(1));
}

void confirmRejectsABusyAmbulanceAndChangesNothing() {
    DispatchManager manager = makeManager();
    const Emergency first = registerOk(manager, "D", Priority::High);
    const Emergency second = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(manager.confirmAssignment(first.id, "AMB-02", updated).ok);

    CHECK(failedWith(manager.confirmAssignment(second.id, "AMB-02", updated), errors::kAmbulanceBusy));
    CHECK(manager.findEmergency(second.id)->status == EmergencyStatus::Pending);
    CHECK_EQ(manager.findAmbulance("AMB-02")->currentEmergencyId, first.id);   // still serving the first
    CHECK_EQ(manager.nextEmergency()->id, second.id);                          // still waiting
}

void confirmRejectsADuplicateAssignment() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(manager.confirmAssignment(emergency.id, "AMB-02", updated).ok);
    CHECK(failedWith(manager.confirmAssignment(emergency.id, "AMB-01", updated), errors::kInvalidState));
    CHECK_EQ(manager.findEmergency(emergency.id)->assignedAmbulanceId, std::string("AMB-02"));
    CHECK(manager.findAmbulance("AMB-01")->status == AmbulanceStatus::Available);
}

void confirmRejectsAnUnreachableAmbulanceAndChangesNothing() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(failedWith(manager.confirmAssignment(emergency.id, "AMB-04", updated), errors::kAmbulanceUnreachable));
    CHECK(manager.findEmergency(emergency.id)->status == EmergencyStatus::Pending);
    CHECK(manager.findAmbulance("AMB-04")->status == AmbulanceStatus::Available);
    CHECK_EQ(manager.nextEmergency()->id, emergency.id);
}

void confirmRejectsUnknownRecordsAndOutOfOrderEmergencies() {
    DispatchManager manager = makeManager();
    const Emergency low = registerOk(manager, "A", Priority::Low);
    const Emergency high = registerOk(manager, "B", Priority::High);
    Emergency updated;
    CHECK(failedWith(manager.confirmAssignment("EM-9999", "AMB-01", updated), errors::kEmergencyNotFound));
    CHECK(failedWith(manager.confirmAssignment(high.id, "AMB-99", updated), errors::kAmbulanceNotFound));
    CHECK(failedWith(manager.confirmAssignment(low.id, "AMB-01", updated), errors::kNotNextInQueue));
    CHECK(manager.findEmergency(low.id)->status == EmergencyStatus::Pending);
    CHECK(manager.findEmergency(high.id)->status == EmergencyStatus::Pending);
}

// ---- hospitals and status changes ---------------------------------------------

void hospitalOptionsAreSortedAndUnreachableOnesComeLast() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    std::vector<HospitalOption> options;
    CHECK(manager.hospitalOptions(emergency.id, options).ok);
    CHECK_EQ(options.size(), static_cast<std::size_t>(3));
    CHECK_EQ(options[0].hospitalId, std::string("H1"));   // D-C-B = 4 km (tie with H2: lowest id)
    CHECK(nearlyEqual(options[0].distanceKm, 4.0));
    CHECK_EQ(options[1].hospitalId, std::string("H2"));   // D-E = 4 km
    CHECK_EQ(options[2].hospitalId, std::string("H3"));   // isolated
    CHECK(!options[2].reachable);
    CHECK(failedWith(manager.hospitalOptions("EM-9999", options), errors::kEmergencyNotFound));
}

void hospitalSpecialtiesFilterBeforeRoutingAndFareIsCalculated() {
    DispatchManager manager;
    auto hospitals = allHospitals();
    hospitals[0].specialties = {"Cardiac"};
    hospitals[1].specialties = {"General"};
    hospitals[2].specialties = {"Respiratory"};
    CHECK(manager.initialize(makeNetwork(), allAmbulances(), hospitals, kSpeedKmh).ok);

    Emergency emergency;
    CHECK(manager.registerEmergency("D", "cardiac event", Priority::High, emergency, "Cardiac").ok);
    std::vector<HospitalOption> options;
    CHECK(manager.hospitalOptions(emergency.id, options).ok);
    CHECK_EQ(options.size(), static_cast<std::size_t>(3));
    CHECK(options[0].eligible);
    CHECK_EQ(options[0].hospitalId, std::string("H1"));
    CHECK(nearlyEqual(options[0].distanceKm, 4.0));
    CHECK(nearlyEqual(options[0].estimatedMinutes, 8.0));
    CHECK(nearlyEqual(options[0].fare.totalPkr, 480.0));
    CHECK(!options[1].eligible);
    CHECK(!options[1].reachable); // unsuitable hospitals are not routed
    CHECK(!options[2].eligible);

    Emergency updated;
    CHECK(manager.confirmAssignment(emergency.id, "AMB-02", updated).ok);
    CHECK(failedWith(manager.selectHospital(emergency.id, "H2", updated), errors::kHospitalUnsuitable));
    CHECK(manager.selectHospital(emergency.id, "H1", updated).ok);
    CHECK(nearlyEqual(updated.hospitalFareTotalPkr, 480.0));
}

void selectHospitalValidatesEverything() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(failedWith(manager.selectHospital(emergency.id, "H1", updated), errors::kInvalidState));   // still Pending
    CHECK(manager.confirmAssignment(emergency.id, "AMB-02", updated).ok);
    CHECK(failedWith(manager.selectHospital("EM-9999", "H1", updated), errors::kEmergencyNotFound));
    CHECK(failedWith(manager.selectHospital(emergency.id, "H99", updated), errors::kHospitalNotFound));
    CHECK(failedWith(manager.selectHospital(emergency.id, "H3", updated), errors::kHospitalUnreachable));
    CHECK(manager.findEmergency(emergency.id)->hospitalId.empty());   // nothing stored by failures
    CHECK(manager.selectHospital(emergency.id, "H2", updated).ok);
    CHECK_EQ(updated.hospitalId, std::string("H2"));
    CHECK(nearlyEqual(updated.hospitalDistanceKm, 4.0));
    CHECK(manager.selectHospital(emergency.id, "H1", updated).ok);   // may be changed before the trip starts
    CHECK_EQ(manager.findEmergency(emergency.id)->hospitalId, std::string("H1"));
}

void fullLifecycleReleasesTheAmbulance() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(manager.confirmAssignment(emergency.id, "AMB-02", updated).ok);
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::EnRoute, updated), errors::kHospitalRequired));
    CHECK(manager.selectHospital(emergency.id, "H1", updated).ok);
    CHECK(manager.updateStatus(emergency.id, EmergencyStatus::EnRoute, updated).ok);
    CHECK(updated.status == EmergencyStatus::EnRoute);
    CHECK(manager.findAmbulance("AMB-02")->status == AmbulanceStatus::Busy);   // still busy en route
    CHECK(manager.updateStatus(emergency.id, EmergencyStatus::Completed, updated).ok);
    CHECK(updated.status == EmergencyStatus::Completed);
    CHECK(manager.findAmbulance("AMB-02")->status == AmbulanceStatus::Available);
    CHECK(manager.findAmbulance("AMB-02")->currentEmergencyId.empty());
}

void invalidStatusTransitionsAreRefused() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Emergency updated;
    // Pending cannot be moved by status updates at all.
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::EnRoute, updated), errors::kInvalidTransition));
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::Completed, updated), errors::kInvalidTransition));
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::Assigned, updated), errors::kInvalidTransition));

    CHECK(manager.confirmAssignment(emergency.id, "AMB-02", updated).ok);
    // Assigned cannot skip to Completed, go back, or repeat.
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::Completed, updated), errors::kInvalidTransition));
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::Pending, updated), errors::kInvalidTransition));
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::Assigned, updated), errors::kInvalidTransition));

    CHECK(manager.selectHospital(emergency.id, "H1", updated).ok);
    CHECK(manager.updateStatus(emergency.id, EmergencyStatus::EnRoute, updated).ok);
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::Assigned, updated), errors::kInvalidTransition));
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::EnRoute, updated), errors::kInvalidTransition));
    CHECK(manager.updateStatus(emergency.id, EmergencyStatus::Completed, updated).ok);
    // Completed is final.
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::EnRoute, updated), errors::kInvalidTransition));
    CHECK(failedWith(manager.updateStatus(emergency.id, EmergencyStatus::Completed, updated), errors::kInvalidTransition));
    CHECK(failedWith(manager.updateStatus("EM-9999", EmergencyStatus::Completed, updated), errors::kEmergencyNotFound));
}

void aReleasedAmbulanceCanBeAssignedAgain() {
    DispatchManager manager = makeManager();
    const Emergency first = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(manager.confirmAssignment(first.id, "AMB-02", updated).ok);
    CHECK(manager.selectHospital(first.id, "H1", updated).ok);
    CHECK(manager.updateStatus(first.id, EmergencyStatus::EnRoute, updated).ok);
    CHECK(manager.updateStatus(first.id, EmergencyStatus::Completed, updated).ok);

    const Emergency second = registerOk(manager, "D", Priority::High);
    Recommendation recommendation;
    CHECK(manager.recommend(second.id, recommendation).ok);
    CHECK_EQ(recommendation.recommended.ambulanceId, std::string("AMB-02"));   // nearest again
}

// ---- routes, stats --------------------------------------------------------------

void findRouteReturnsDistanceRouteAndHandlesBadInput() {
    DispatchManager manager = makeManager();
    RouteInfo route;
    CHECK(manager.findRoute("A", "F", route).ok);
    CHECK(route.reachable);
    CHECK(nearlyEqual(route.distanceKm, 12.0));
    CHECK_EQ(route.routeLocationIds.front(), std::string("A"));
    CHECK_EQ(route.routeLocationIds.back(), std::string("F"));

    CHECK(manager.findRoute("A", "A", route).ok);
    CHECK(route.reachable);
    CHECK_EQ(route.distanceKm, 0.0);

    CHECK(manager.findRoute("A", "G", route).ok);   // disconnected: valid answer, not an error
    CHECK(!route.reachable);
    CHECK(route.routeLocationIds.empty());

    CHECK(failedWith(manager.findRoute("A", "NOPE", route), errors::kUnknownLocation));
    CHECK(failedWith(manager.findRoute("NOPE", "A", route), errors::kUnknownLocation));
}

void statsCountEmergenciesAndAmbulances() {
    DispatchManager manager = makeManager();
    const Emergency first = registerOk(manager, "D", Priority::High);
    registerOk(manager, "A", Priority::Low);
    Emergency updated;
    CHECK(manager.confirmAssignment(first.id, "AMB-02", updated).ok);
    const DashboardStats stats = manager.stats();
    CHECK_EQ(stats.pending, 1);
    CHECK_EQ(stats.assigned, 1);
    CHECK_EQ(stats.totalEmergencies, 2);
    CHECK_EQ(stats.ambulancesBusy, 1);
    CHECK_EQ(stats.ambulancesAvailable, 3);
    CHECK_EQ(stats.hospitals, 3);
    CHECK_EQ(stats.locations, 7);
    CHECK_EQ(stats.roads, 7);
}

// ---- saving and restoring state ---------------------------------------------------

void exportAndImportRestoreEverythingIncludingQueueOrder() {
    DispatchManager original = makeManager();
    const Emergency e1 = registerOk(original, "D", Priority::High);
    const Emergency e2 = registerOk(original, "A", Priority::Low);
    const Emergency e3 = registerOk(original, "B", Priority::High);
    Emergency updated;
    CHECK(original.confirmAssignment(e1.id, "AMB-02", updated).ok);
    CHECK(original.selectHospital(e1.id, "H1", updated).ok);

    DispatchManager restored = makeManager();
    CHECK(restored.importState(original.exportState()).ok);

    CHECK_EQ(restored.allEmergencies().size(), static_cast<std::size_t>(3));
    CHECK(restored.findAmbulance("AMB-02")->status == AmbulanceStatus::Busy);   // derived from the emergency
    CHECK_EQ(restored.findAmbulance("AMB-02")->currentEmergencyId, e1.id);
    CHECK_EQ(restored.findEmergency(e1.id)->hospitalId, std::string("H1"));
    CHECK(restored.findEmergency(e1.id)->status == EmergencyStatus::Assigned);

    // Pending emergencies keep their priority + FIFO order: e3 (High) before e2 (Low).
    const std::vector<Emergency> queue = restored.waitingQueue();
    CHECK_EQ(queue.size(), static_cast<std::size_t>(2));
    CHECK_EQ(queue[0].id, e3.id);
    CHECK_EQ(queue[1].id, e2.id);

    // The sequence counter continues (EM-0004), it does not restart.
    const Emergency next = registerOk(restored, "C", Priority::Medium);
    CHECK_EQ(next.id, makeEmergencyId(4));
}

void sequenceCounterSurvivesWhenEveryEmergencyHasLeftTheQueue() {
    DispatchManager original = makeManager();
    const Emergency e1 = registerOk(original, "D", Priority::High);
    Emergency updated;
    CHECK(original.confirmAssignment(e1.id, "AMB-02", updated).ok);   // queue is now empty

    DispatchManager restored = makeManager();
    CHECK(restored.importState(original.exportState()).ok);
    CHECK_EQ(registerOk(restored, "A", Priority::Low).id, makeEmergencyId(2));   // not EM-0001 again
}

void importRejectsInconsistentStateAndChangesNothing() {
    DispatchManager source = makeManager();
    const Emergency e1 = registerOk(source, "D", Priority::High);
    const Emergency e2 = registerOk(source, "D", Priority::High);
    Emergency updated;
    CHECK(source.confirmAssignment(e1.id, "AMB-02", updated).ok);
    const StateSnapshot good = source.exportState();

    DispatchManager target = makeManager();
    CHECK(target.importState(good).ok);
    const std::size_t sizeBefore = target.allEmergencies().size();

    StateSnapshot unknownLocation = good;
    unknownLocation.emergencies[0].locationId = "NOWHERE";
    CHECK(failedWith(target.importState(unknownLocation), errors::kInconsistentData));

    StateSnapshot badPriority = good;
    badPriority.emergencies[0].priority = static_cast<Priority>(99);
    CHECK(failedWith(target.importState(badPriority), errors::kInconsistentData));

    StateSnapshot counterTooLow = good;
    counterTooLow.nextSequence = 1;
    CHECK(failedWith(target.importState(counterTooLow), errors::kInconsistentData));

    StateSnapshot unknownAmbulance = good;
    unknownAmbulance.emergencies[0].assignedAmbulanceId = "AMB-99";
    CHECK(failedWith(target.importState(unknownAmbulance), errors::kInconsistentData));

    // Two ACTIVE emergencies cannot share one ambulance.
    StateSnapshot sharedAmbulance = good;
    sharedAmbulance.emergencies[1].status = EmergencyStatus::Assigned;
    sharedAmbulance.emergencies[1].assignedAmbulanceId = sharedAmbulance.emergencies[0].assignedAmbulanceId;
    CHECK(failedWith(target.importState(sharedAmbulance), errors::kInconsistentData));

    StateSnapshot pendingWithAssignment = good;
    pendingWithAssignment.emergencies[1].assignedAmbulanceId = "AMB-01";
    CHECK(failedWith(target.importState(pendingWithAssignment), errors::kInconsistentData));

    StateSnapshot wrongId = good;
    wrongId.emergencies[1].id = "EM-0777";
    CHECK(failedWith(target.importState(wrongId), errors::kInconsistentData));

    // After all the refusals the manager still holds the earlier valid state.
    CHECK_EQ(target.allEmergencies().size(), sizeBefore);
    CHECK_EQ(target.nextEmergency()->id, e2.id);
    CHECK(target.findAmbulance("AMB-02")->status == AmbulanceStatus::Busy);
}

void resetClearsEverything() {
    DispatchManager manager = makeManager();
    const Emergency emergency = registerOk(manager, "D", Priority::High);
    Emergency updated;
    CHECK(manager.confirmAssignment(emergency.id, "AMB-02", updated).ok);
    manager.resetState();
    CHECK(manager.allEmergencies().empty());
    CHECK(!manager.nextEmergency().has_value());
    CHECK_EQ(manager.stats().ambulancesBusy, 0);
    CHECK_EQ(registerOk(manager, "A", Priority::Low).id, makeEmergencyId(1));
}

}  // namespace

void runDispatchManagerTests() {
    RUN_TEST(initializeRejectsInvalidConfiguration);
    RUN_TEST(registerRejectsUnknownLocationInvalidPriorityAndBadDescription);
    RUN_TEST(registerAcceptsLongestDescriptionAndTrimsSpaces);
    RUN_TEST(registeredEmergencyIsPendingAndQueued);
    RUN_TEST(higherPriorityIsNextAndEqualPriorityIsFifo);
    RUN_TEST(recommendPicksTheShortestValidDistance);
    RUN_TEST(recommendWithoutIdUsesTheNextEmergency);
    RUN_TEST(recommendExcludesUnreachableAmbulances);
    RUN_TEST(recommendExcludesBusyAmbulancesAndTiesGoToTheLowestId);
    RUN_TEST(recommendHandlesNoAmbulanceAvailable);
    RUN_TEST(recommendHandlesNoAmbulanceThatCanReachTheIncident);
    RUN_TEST(recommendWorksWithNoAmbulancesAtAll);
    RUN_TEST(ambulanceAlreadyAtTheIncidentHasDistanceZero);
    RUN_TEST(recommendRefusesInvalidRequests);
    RUN_TEST(recommendDoesNotChangeAnyState);
    RUN_TEST(confirmAssignsTheAmbulanceAndAdvancesTheQueue);
    RUN_TEST(confirmRejectsABusyAmbulanceAndChangesNothing);
    RUN_TEST(confirmRejectsADuplicateAssignment);
    RUN_TEST(confirmRejectsAnUnreachableAmbulanceAndChangesNothing);
    RUN_TEST(confirmRejectsUnknownRecordsAndOutOfOrderEmergencies);
    RUN_TEST(hospitalOptionsAreSortedAndUnreachableOnesComeLast);
    RUN_TEST(selectHospitalValidatesEverything);
    RUN_TEST(hospitalSpecialtiesFilterBeforeRoutingAndFareIsCalculated);
    RUN_TEST(fullLifecycleReleasesTheAmbulance);
    RUN_TEST(invalidStatusTransitionsAreRefused);
    RUN_TEST(aReleasedAmbulanceCanBeAssignedAgain);
    RUN_TEST(findRouteReturnsDistanceRouteAndHandlesBadInput);
    RUN_TEST(statsCountEmergenciesAndAmbulances);
    RUN_TEST(exportAndImportRestoreEverythingIncludingQueueOrder);
    RUN_TEST(sequenceCounterSurvivesWhenEveryEmergencyHasLeftTheQueue);
    RUN_TEST(importRejectsInconsistentStateAndChangesNothing);
    RUN_TEST(resetClearsEverything);
}
