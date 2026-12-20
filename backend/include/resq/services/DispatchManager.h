// DispatchManager.h
// ---------------------------------------------------------------------------
// The "brain" of ResQ. It owns the road Graph, the SIMULATED traffic, the
// ambulance and hospital records, the custom EmergencyPriorityQueue and every
// emergency record, and it enforces ALL dispatch rules. It knows nothing about
// HTTP or JSON: the API layer only translates requests into calls on this class.
//
// Which DSA is used where:
//   registerEmergency -> EmergencyPriorityQueue::insert        (heap, O(log n))
//   nextEmergency     -> EmergencyPriorityQueue::peek          (heap, O(1))
//   recommend         -> findPath() (Dijkstra + traffic) once per available ambulance
//   confirmAssignment -> findPath() + EmergencyPriorityQueue::extractNext
//   hospital options  -> findPath() once per hospital
//   dijkstraTrace     -> findPath() with a trace
//   traffic changes   -> only change road costs; every route is recomputed on demand
//
// AMBULANCE SELECTION RULE (traffic-aware):
//   1. lowest traffic-adjusted ETA
//   2. shortest route distance (km)
//   3. lowest ambulance id
// ---------------------------------------------------------------------------
#ifndef RESQ_SERVICES_DISPATCH_MANAGER_H
#define RESQ_SERVICES_DISPATCH_MANAGER_H

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "resq/core/Dijkstra.h"
#include "resq/core/EmergencyPriorityQueue.h"
#include "resq/core/Graph.h"
#include "resq/core/Traffic.h"
#include "resq/domain/Ambulance.h"
#include "resq/domain/Emergency.h"
#include "resq/domain/Hospital.h"
#include "resq/domain/OpResult.h"

namespace resq {

// Longest accepted emergency description (characters).
inline constexpr std::size_t kDefaultMaxDescriptionLength = 200;

struct FareBreakdown {
    double basePkr = 0.0;
    double distancePkr = 0.0;
    double timePkr = 0.0;
    double totalPkr = 0.0;
};

// Costs and ETAs are compared after rounding to 1/1,000,000, so two values that
// differ only by floating-point noise count as a TIE.
inline constexpr double kDistanceKeyScale = 1000000.0;

// Simulated trips run faster than real time so a demo does not take minutes:
// 1 real second = timeScale simulated seconds. Allowed range:
inline constexpr double kDefaultTimeScale = 10.0;
inline constexpr double kMinTimeScale = 1.0;
inline constexpr double kMaxTimeScale = 600.0;

// The ambulance waits this long (simulated minutes) at the emergency to pick up the patient.
inline constexpr double kPickupDwellMinutes = 0.5;

// Reasons an ambulance is left out of a recommendation.
inline constexpr const char* kExcludedBusy = "BUSY";
inline constexpr const char* kExcludedUnreachable = "UNREACHABLE";         // no road route at all
inline constexpr const char* kExcludedBlocked = "BLOCKED_BY_TRAFFIC";      // reachable only through a blocked road

// One road of a route together with its (simulated) traffic.
struct RouteSegment {
    int edgeId = -1;
    std::string fromLocationId;
    std::string toLocationId;
    std::string roadName;
    double distanceKm = 0.0;
    TrafficLevel traffic = TrafficLevel::Clear;
};

struct AmbulanceCandidate {
    std::string ambulanceId;
    std::string baseLocationId;
    double distanceKm = 0.0;          // physical length of the fastest route base -> incident
    double trafficCostKm = 0.0;       // traffic-adjusted cost of that route
    double estimatedMinutes = 0.0;    // SIMULATED traffic-adjusted ETA
    double freeFlowMinutes = 0.0;     // the same route with every road Clear
    double shortestDistanceKm = 0.0;  // physically shortest route (ignores traffic)
    TrafficLevel worstTraffic = TrafficLevel::Clear;  // worst level on the chosen route
    std::vector<std::string> routeLocationIds;  // base first, incident last
    std::vector<RouteSegment> segments;
};

struct ExcludedAmbulance {
    std::string ambulanceId;
    std::string reason;  // kExcludedBusy / kExcludedUnreachable / kExcludedBlocked
};

struct Recommendation {
    std::string emergencyId;
    std::string incidentLocationId;
    bool found = false;                         // false: nobody can be recommended
    AmbulanceCandidate recommended;             // valid only when found
    std::vector<AmbulanceCandidate> candidates; // every valid ambulance, best first
    std::vector<ExcludedAmbulance> excluded;
    std::string message;
    std::string explanation;                    // WHY the winner won
    std::string tieBreak;                       // "none", "distance" or "ambulanceId"
    std::string closestByDistanceId;            // physically closest available ambulance
    bool trafficChangedWinner = false;          // winner differs from the closest-by-distance one
    DijkstraTrace trace;                        // real Dijkstra trace for the winner's route
};

struct HospitalOption {
    std::string hospitalId;
    std::string name;
    std::string locationId;
    bool reachable = false;
    double distanceKm = 0.0;          // incident -> hospital (when reachable)
    double estimatedMinutes = 0.0;    // SIMULATED traffic-adjusted ETA
    bool eligible = false;            // hospital supports this emergency category
    std::vector<std::string> specialties;
    FareBreakdown fare;
    std::vector<std::string> routeLocationIds;
};

struct RouteInfo {
    std::string fromLocationId;
    std::string toLocationId;
    bool reachable = false;
    double distanceKm = 0.0;
    double estimatedMinutes = 0.0;
    std::vector<std::string> routeLocationIds;
};

// Everything the "Dijkstra visualisation" needs for one route.
struct RouteTrace {
    std::string fromLocationId;
    std::string toLocationId;
    bool reachable = false;
    double distanceKm = 0.0;
    double costKm = 0.0;
    double estimatedMinutes = 0.0;
    std::vector<std::string> routeLocationIds;
    std::vector<RouteSegment> segments;
    DijkstraTrace trace;
};

// Where the ambulance is on its journey. It is always on one road of one of the two routes
// (or exactly at a node). `fraction` is how far along that road it is (0 = fromLocationId,
// 1 = toLocationId).
struct TripPosition {
    std::string leg;                 // "ambulance" (base -> emergency), "hospital", or "" (no trip yet)
    int segmentIndex = 0;            // which road of the leg (0 = first)
    std::string fromLocationId;
    std::string toLocationId;
    double fraction = 0.0;
    std::string atLocationId;        // set when the ambulance is exactly at a node
};

// Simulated progress of one trip (see tripProgress).
struct TripProgress {
    std::string phase;            // "NotStarted", "ToIncident", "AtIncident", "ToHospital", "Completed"
    double percent = 0.0;         // 0..100 of the whole trip
    double elapsedMinutes = 0.0;  // simulated minutes since the trip started
    double totalMinutes = 0.0;    // ambulance ETA + pickup + hospital ETA
    double remainingMinutes = 0.0;
    bool paused = false;          // the simulation clock is paused
    TripPosition position;
};

struct DashboardStats {
    int pending = 0;
    int assigned = 0;
    int enRoute = 0;
    int completed = 0;
    int totalEmergencies = 0;
    int ambulancesAvailable = 0;
    int ambulancesBusy = 0;
    int hospitals = 0;
    int locations = 0;
    int roads = 0;
    int roadsModerate = 0;
    int roadsHeavy = 0;
    int roadsBlocked = 0;
};

// A road whose traffic is not Clear (what is saved to disk).
struct TrafficEntry {
    std::string fromId;
    std::string toId;
    TrafficLevel level = TrafficLevel::Clear;
};

// What must be saved to disk. Ambulance status is NOT saved: it is derived from
// the emergencies (an ambulance is Busy exactly when an Assigned/En Route
// emergency uses it), so the two can never disagree.
struct StateSnapshot {
    int nextSequence = kFirstSequenceNumber;
    std::vector<Emergency> emergencies;
    std::vector<TrafficEntry> traffic;     // only non-Clear roads
    double timeScale = kDefaultTimeScale;
    double simMinutes = 0.0;            // the simulation clock
    bool paused = false;
    long long savedAtMillis = 0;        // real time of saving (a running clock catches up after a restart)
};

class DispatchManager {
public:
    // Loads the fixed data. Fails (and changes nothing) when ids are empty or
    // duplicated, a base/hospital location is not in the graph, or the speed
    // is not a positive number. All ambulances start Available, all roads Clear.
    OpResult initialize(Graph graph, std::vector<Ambulance> ambulances,
                        std::vector<Hospital> hospitals, double assumedSpeedKmh,
                        std::size_t maxDescriptionLength = kDefaultMaxDescriptionLength,
                        FarePolicy farePolicy = {});

    // Locations that can NOT be an emergency pickup (hospitals, ambulance bases).
    // Empty by default. Unknown ids are ignored.
    void setNonPickupLocations(std::unordered_set<std::string> locationIds);
    bool isPickupAllowed(const std::string& locationId) const;

    // The clock used for trip timing (seconds since 1970). Tests replace it.
    void setClock(std::function<long long()> clock);
    long long now() const;      // seconds (for the times stored in records)
    long long nowMs() const;    // milliseconds (for the simulation clock)

    // --- emergencies ---------------------------------------------------
    OpResult registerEmergency(const std::string& locationId, const std::string& description,
                               Priority priority, Emergency& created,
                               const std::string& emergencyType = "General");
    std::optional<Emergency> nextEmergency() const;       // head of the queue
    std::vector<Emergency> waitingQueue() const;           // Pending, in service order
    int queuePositionOf(const std::string& emergencyId) const;  // 1-based, 0 = not waiting
    const std::vector<Emergency>& allEmergencies() const;  // by arrival
    const Emergency* findEmergency(const std::string& emergencyId) const;

    // --- dispatch ------------------------------------------------------
    // Advice only; changes nothing. emergencyId may be empty = "the next one".
    OpResult recommend(const std::string& emergencyId, Recommendation& out) const;

    // The dispatcher's explicit confirmation. Recomputes the route itself.
    OpResult confirmAssignment(const std::string& emergencyId, const std::string& ambulanceId,
                               Emergency& updated);

    OpResult hospitalOptions(const std::string& emergencyId, std::vector<HospitalOption>& out) const;
    OpResult selectHospital(const std::string& emergencyId, const std::string& hospitalId,
                            Emergency& updated);

    // Assigned -> En Route (needs a hospital) and En Route -> Completed.
    OpResult updateStatus(const std::string& emergencyId, EmergencyStatus target,
                          Emergency& updated);

    // Fastest road route between any two locations (uses current traffic).
    OpResult findRoute(const std::string& fromId, const std::string& toId, RouteInfo& out) const;
    // Same route WITH the step-by-step Dijkstra trace.
    OpResult dijkstraTrace(const std::string& fromId, const std::string& toId, RouteTrace& out) const;

    // --- simulated trips -------------------------------------------------
    TripProgress tripProgress(const Emergency& emergency) const;
    // Completes every En Route trip whose simulated time has elapsed (releasing
    // the ambulance). Returns how many trips were completed.
    int advanceTrips();
    double timeScale() const { return timeScale_; }
    OpResult setTimeScale(double scale);

    // The SIMULATION CLOCK: simulated minutes since the simulation started (or was reset).
    // It grows by (real seconds x timeScale / 60) while running and stands still while paused.
    // Every trip position is calculated from this one clock.
    double simulationMinutes() const;
    bool paused() const { return paused_; }
    void pauseSimulation();    // stops the clock (does nothing if already paused)
    void resumeSimulation();   // continues from exactly where it stopped

    // --- simulated traffic -----------------------------------------------
    const TrafficMap& traffic() const { return traffic_; }
    TrafficLevel trafficOnRoad(int edgeId) const;
    OpResult setTraffic(int edgeId, TrafficLevel level);
    OpResult setTrafficBetween(const std::string& fromId, const std::string& toId, TrafficLevel level);
    // Presets: "clear", "moderate", "heavy", "rush_hour" (fixed pattern, never Blocked).
    OpResult applyTrafficPreset(const std::string& presetName);
    void resetTraffic();

    // --- read access ---------------------------------------------------
    const Graph& graph() const;
    const std::vector<Ambulance>& ambulances() const;
    const std::vector<Hospital>& hospitals() const;
    const Ambulance* findAmbulance(const std::string& ambulanceId) const;
    const Hospital* findHospital(const std::string& hospitalId) const;
    double assumedSpeedKmh() const;
    const FarePolicy& farePolicy() const { return farePolicy_; }
    std::size_t maxDescriptionLength() const { return maxDescriptionLength_; }
    DashboardStats stats() const;

    // --- persistence support ---------------------------------------------
    StateSnapshot exportState() const;
    OpResult importState(const StateSnapshot& snapshot);
    // Back to "no emergencies, all ambulances Available, all roads Clear, counter at 1".
    void resetState();

private:
    OpResult requireNextPending(const std::string& emergencyId, const Emergency*& found) const;
    Ambulance* findAmbulanceMutable(const std::string& ambulanceId);
    double etaFromCost(double costKm) const;
    bool hospitalSupports(const Hospital& hospital, const std::string& emergencyType) const;
    FareBreakdown calculateFare(double distanceKm, double minutes) const;
    std::vector<std::string> locationIdsOf(const std::vector<int>& path) const;
    std::vector<RouteSegment> segmentsOf(const PathResult& path) const;
    AmbulanceCandidate makeCandidate(const Ambulance& ambulance, const PathResult& fastest,
                                     const PathResult& shortest) const;
    void releaseAmbulanceOf(Emergency& record);
    void syncClock();  // fold the real time passed since the last sync into simMinutes_
    std::vector<double> legMinutesOf(const PathResult& path) const;
    TripPosition positionOnLeg(const std::string& legName, const std::vector<std::string>& route,
                               const std::vector<double>& legMinutes, double legEta,
                               double elapsedInLeg) const;

    Graph graph_;
    TrafficMap traffic_;                               // one level per road (edge id)
    std::vector<Ambulance> ambulances_;
    std::vector<Hospital> hospitals_;
    double assumedSpeedKmh_ = 0.0;
    FarePolicy farePolicy_;
    std::size_t maxDescriptionLength_ = kDefaultMaxDescriptionLength;
    double timeScale_ = kDefaultTimeScale;
    double simMinutes_ = 0.0;            // simulation clock as of lastRealMs_
    long long lastRealMs_ = 0;           // real time (milliseconds) of the last sync
    bool paused_ = false;
    std::unordered_set<std::string> nonPickupLocations_;
    std::function<long long()> clock_;   // real time in MILLISECONDS

    EmergencyPriorityQueue queue_;                    // custom heap of waiting emergencies
    std::vector<Emergency> emergencies_;              // every emergency, by arrival
    std::unordered_map<std::string, std::size_t> emergencyIndex_;  // id -> position
};

}  // namespace resq

#endif  // RESQ_SERVICES_DISPATCH_MANAGER_H
