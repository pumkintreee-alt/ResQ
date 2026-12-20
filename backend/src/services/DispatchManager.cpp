// DispatchManager.cpp
#include "resq/services/DispatchManager.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <unordered_set>

#include "resq/core/Dijkstra.h"

namespace resq {

namespace {

// Removes spaces/tabs/newlines at both ends.
std::string trim(const std::string& text) {
    const char* whitespace = " \t\r\n";
    const std::size_t first = text.find_first_not_of(whitespace);
    if (first == std::string::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(whitespace);
    return text.substr(first, last - first + 1);
}

// Integer key used to compare distances (see kDistanceKeyScale).
long long distanceKey(double distanceKm) {
    return std::llround(distanceKm * kDistanceKeyScale);
}

// "6.4" style number for explanation texts.
std::string oneDecimal(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.1f", value);
    return buffer;
}

// Real time in MILLISECONDS since 1970 (the simulation needs finer than 1 second so the
// ambulance moves smoothly).
long long systemMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch()).count();
}

bool isActive(EmergencyStatus status) {
    return status == EmergencyStatus::Assigned || status == EmergencyStatus::EnRoute;
}

}  // namespace

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------

OpResult DispatchManager::initialize(Graph graph, std::vector<Ambulance> ambulances,
                                     std::vector<Hospital> hospitals, double assumedSpeedKmh,
                                     std::size_t maxDescriptionLength, FarePolicy farePolicy) {
    if (!std::isfinite(assumedSpeedKmh) || assumedSpeedKmh <= 0.0) {
        return OpResult::failure(errors::kInvalidField,
                                 "The assumed average speed must be a positive number.");
    }
    if (maxDescriptionLength == 0) {
        return OpResult::failure(errors::kInvalidField,
                                 "The maximum description length must be at least 1.");
    }
    if (!std::isfinite(farePolicy.baseFarePkr) || farePolicy.baseFarePkr < 0.0 ||
        !std::isfinite(farePolicy.perKmPkr) || farePolicy.perKmPkr < 0.0 ||
        !std::isfinite(farePolicy.perMinutePkr) || farePolicy.perMinutePkr < 0.0) {
        return OpResult::failure(errors::kInvalidField,
                                 "Fare policy values must be finite and non-negative.");
    }

    std::unordered_set<std::string> seenAmbulanceIds;
    for (const Ambulance& ambulance : ambulances) {
        if (ambulance.id.empty()) {
            return OpResult::failure(errors::kInvalidField, "An ambulance id must not be empty.");
        }
        if (!seenAmbulanceIds.insert(ambulance.id).second) {
            return OpResult::failure(errors::kDuplicateId,
                                     "Duplicate ambulance id '" + ambulance.id + "'.");
        }
        if (!graph.hasVertex(ambulance.baseLocationId)) {
            return OpResult::failure(errors::kUnknownLocation,
                                     "Ambulance '" + ambulance.id + "' has an unknown base location '" +
                                         ambulance.baseLocationId + "'.");
        }
    }

    std::unordered_set<std::string> seenHospitalIds;
    for (const Hospital& hospital : hospitals) {
        if (hospital.id.empty()) {
            return OpResult::failure(errors::kInvalidField, "A hospital id must not be empty.");
        }
        if (!seenHospitalIds.insert(hospital.id).second) {
            return OpResult::failure(errors::kDuplicateId,
                                     "Duplicate hospital id '" + hospital.id + "'.");
        }
        if (!graph.hasVertex(hospital.locationId)) {
            return OpResult::failure(errors::kUnknownLocation,
                                     "Hospital '" + hospital.id + "' has an unknown location '" +
                                         hospital.locationId + "'.");
        }
    }

    // Everything is valid: now (and only now) change the object.
    graph_ = std::move(graph);
    ambulances_ = std::move(ambulances);
    hospitals_ = std::move(hospitals);
    assumedSpeedKmh_ = assumedSpeedKmh;
    maxDescriptionLength_ = maxDescriptionLength;
    farePolicy_ = farePolicy;
    nonPickupLocations_.clear();
    timeScale_ = kDefaultTimeScale;
    if (!clock_) {
        clock_ = systemMillis;
    }
    resetState();
    return OpResult::success();
}

void DispatchManager::setNonPickupLocations(std::unordered_set<std::string> locationIds) {
    nonPickupLocations_ = std::move(locationIds);
}

bool DispatchManager::isPickupAllowed(const std::string& locationId) const {
    return graph_.hasVertex(locationId) && nonPickupLocations_.count(locationId) == 0;
}

// `clock` returns SECONDS (simple for tests); it is stored as milliseconds.
void DispatchManager::setClock(std::function<long long()> clock) {
    if (clock) {
        clock_ = [clock]() { return clock() * 1000LL; };
    } else {
        clock_ = systemMillis;
    }
    lastRealMs_ = nowMs();  // the new clock starts counting from here
}

long long DispatchManager::nowMs() const { return clock_ ? clock_() : systemMillis(); }
long long DispatchManager::now() const { return nowMs() / 1000; }

void DispatchManager::resetState() {
    simMinutes_ = 0.0;           // the simulation clock starts again, running
    paused_ = false;
    lastRealMs_ = nowMs();
    resetTraffic();
    queue_ = EmergencyPriorityQueue();
    emergencies_.clear();
    emergencyIndex_.clear();
    for (Ambulance& ambulance : ambulances_) {
        ambulance.status = AmbulanceStatus::Available;
        ambulance.currentEmergencyId.clear();
    }
}

// ---------------------------------------------------------------------------
// Emergencies
// ---------------------------------------------------------------------------

OpResult DispatchManager::registerEmergency(const std::string& locationId,
                                            const std::string& description, Priority priority,
                                            Emergency& created, const std::string& emergencyType) {
    if (!graph_.hasVertex(locationId)) {
        return OpResult::failure(errors::kUnknownLocation,
                                 "Unknown location id '" + locationId + "'.");
    }
    if (!isPickupAllowed(locationId)) {
        return OpResult::failure(errors::kInvalidPickup,
                                 "Location '" + locationId + "' is a hospital or an ambulance base "
                                 "and can not be an emergency pickup area.");
    }
    if (!isValidPriority(priority)) {
        return OpResult::failure(errors::kInvalidPriority, "Priority must be High, Medium or Low.");
    }
    const std::string cleanType = trim(emergencyType);
    if (cleanType != "General" && cleanType != "Cardiac" && cleanType != "Respiratory") {
        return OpResult::failure(errors::kInvalidField,
                                 "Emergency type must be General, Cardiac or Respiratory.");
    }
    const std::string cleanDescription = trim(description);
    if (cleanDescription.empty()) {
        return OpResult::failure(errors::kInvalidField, "Description must not be empty.");
    }
    if (cleanDescription.size() > maxDescriptionLength_) {
        return OpResult::failure(errors::kInvalidField,
                                 "Description must be at most " +
                                     std::to_string(maxDescriptionLength_) + " characters.");
    }

    Emergency request;
    request.locationId = locationId;
    request.description = cleanDescription;
    request.priority = priority;
    request.emergencyType = cleanType;
    request.createdAt = now();

    // The custom heap stamps the sequence number and id and keeps the order.
    const std::optional<Emergency> stored = queue_.insert(request);
    if (!stored.has_value()) {
        return OpResult::failure(errors::kInvalidPriority, "Priority must be High, Medium or Low.");
    }

    emergencies_.push_back(*stored);
    emergencyIndex_[stored->id] = emergencies_.size() - 1;
    created = *stored;
    return OpResult::success();
}

std::optional<Emergency> DispatchManager::nextEmergency() const {
    const std::optional<Emergency> head = queue_.peek();  // O(1)
    if (!head.has_value()) {
        return std::nullopt;
    }
    const Emergency* record = findEmergency(head->id);
    return record != nullptr ? *record : *head;
}

std::vector<Emergency> DispatchManager::waitingQueue() const {
    std::vector<Emergency> result;
    for (const Emergency& queued : queue_.snapshotInOrder()) {
        const Emergency* record = findEmergency(queued.id);
        result.push_back(record != nullptr ? *record : queued);
    }
    return result;
}

int DispatchManager::queuePositionOf(const std::string& emergencyId) const {
    int position = 1;
    for (const Emergency& queued : queue_.snapshotInOrder()) {
        if (queued.id == emergencyId) {
            return position;
        }
        ++position;
    }
    return 0;
}

const std::vector<Emergency>& DispatchManager::allEmergencies() const {
    return emergencies_;
}

const Emergency* DispatchManager::findEmergency(const std::string& emergencyId) const {
    const auto found = emergencyIndex_.find(emergencyId);
    if (found == emergencyIndex_.end()) {
        return nullptr;
    }
    return &emergencies_[found->second];
}

// ---------------------------------------------------------------------------
// Dispatch
// ---------------------------------------------------------------------------

// Shared by recommend() and confirmAssignment(): the emergency must exist, be
// Pending, and be the HEAD of the priority queue.
OpResult DispatchManager::requireNextPending(const std::string& emergencyId,
                                             const Emergency*& found) const {
    found = findEmergency(emergencyId);
    if (found == nullptr) {
        return OpResult::failure(errors::kEmergencyNotFound,
                                 "Emergency '" + emergencyId + "' does not exist.");
    }
    if (found->status != EmergencyStatus::Pending) {
        return OpResult::failure(errors::kInvalidState,
                                 "Emergency '" + emergencyId + "' is already " +
                                     statusToString(found->status) + ".");
    }
    const std::optional<Emergency> head = queue_.peek();
    if (!head.has_value() || head->id != emergencyId) {
        const std::string blocker = head.has_value() ? head->id : "another emergency";
        return OpResult::failure(errors::kNotNextInQueue,
                                 "Emergency '" + emergencyId + "' is not next in the queue. '" +
                                     blocker + "' has priority and must be handled first.");
    }
    return OpResult::success();
}

OpResult DispatchManager::recommend(const std::string& emergencyId, Recommendation& out) const {
    out = Recommendation();

    const Emergency* target = nullptr;
    if (emergencyId.empty()) {
        const std::optional<Emergency> head = queue_.peek();
        if (!head.has_value()) {
            return OpResult::failure(errors::kNoPendingEmergency, "There are no pending emergencies.");
        }
        target = findEmergency(head->id);
        if (target == nullptr) {
            return OpResult::failure(errors::kInconsistentData, "The emergency queue is inconsistent.");
        }
    } else {
        const OpResult check = requireNextPending(emergencyId, target);
        if (!check.ok) {
            return check;
        }
    }

    out.emergencyId = target->id;
    out.incidentLocationId = target->locationId;
    const int incidentIndex = graph_.indexOf(target->locationId);

    int availableCount = 0;
    for (const Ambulance& ambulance : ambulances_) {
        // Rule: a busy ambulance is never recommended.
        if (ambulance.status == AmbulanceStatus::Busy) {
            out.excluded.push_back(ExcludedAmbulance{ambulance.id, kExcludedBusy});
            continue;
        }
        ++availableCount;

        const int baseIndex = graph_.indexOf(ambulance.baseLocationId);
        // Dijkstra WITH the current traffic: the fastest route (blocked roads are skipped).
        const PathResult fastest = findPath(graph_, baseIndex, incidentIndex, &traffic_, nullptr);
        // Dijkstra WITHOUT traffic: the physically shortest route (for the explanation).
        const PathResult shortest = shortestPath(graph_, baseIndex, incidentIndex);

        // Rule: an ambulance that cannot reach the incident is excluded.
        if (!fastest.reachable) {
            out.excluded.push_back(ExcludedAmbulance{
                ambulance.id, shortest.reachable ? kExcludedBlocked : kExcludedUnreachable});
            continue;
        }
        out.candidates.push_back(makeCandidate(ambulance, fastest, shortest));
    }

    // SELECTION RULE: 1. lowest traffic-adjusted ETA  2. shortest route distance
    //                 3. lowest ambulance id.  (Keys are rounded, see kDistanceKeyScale.)
    std::sort(out.candidates.begin(), out.candidates.end(),
              [](const AmbulanceCandidate& left, const AmbulanceCandidate& right) {
                  const long long leftEta = distanceKey(left.estimatedMinutes);
                  const long long rightEta = distanceKey(right.estimatedMinutes);
                  if (leftEta != rightEta) {
                      return leftEta < rightEta;
                  }
                  const long long leftDistance = distanceKey(left.distanceKm);
                  const long long rightDistance = distanceKey(right.distanceKm);
                  if (leftDistance != rightDistance) {
                      return leftDistance < rightDistance;
                  }
                  return left.ambulanceId < right.ambulanceId;
              });

    if (out.candidates.empty()) {
        out.tieBreak = "none";
        if (availableCount == 0) {
            out.message = "No ambulance is available: all ambulances are busy.";
        } else {
            out.message = "No available ambulance can reach this location by road"
                          " (unreachable or blocked by traffic).";
        }
        out.explanation = out.message;
        return OpResult::success();
    }

    out.found = true;
    out.recommended = out.candidates.front();
    out.message = "Ambulance " + out.recommended.ambulanceId + " has the lowest traffic-adjusted ETA.";

    // Which available ambulance is physically closest (ignoring traffic)?
    const AmbulanceCandidate* closest = &out.candidates.front();
    for (const AmbulanceCandidate& candidate : out.candidates) {
        const long long key = distanceKey(candidate.shortestDistanceKm);
        const long long bestKey = distanceKey(closest->shortestDistanceKm);
        if (key < bestKey || (key == bestKey && candidate.ambulanceId < closest->ambulanceId)) {
            closest = &candidate;
        }
    }
    out.closestByDistanceId = closest->ambulanceId;
    out.trafficChangedWinner = closest->ambulanceId != out.recommended.ambulanceId;

    // Which rule decided it?
    out.tieBreak = "none";
    if (out.candidates.size() > 1) {
        const AmbulanceCandidate& first = out.candidates[0];
        const AmbulanceCandidate& second = out.candidates[1];
        if (distanceKey(first.estimatedMinutes) == distanceKey(second.estimatedMinutes)) {
            out.tieBreak = distanceKey(first.distanceKm) != distanceKey(second.distanceKm)
                               ? "distance" : "ambulanceId";
        }
    }

    // A readable explanation of the decision.
    std::string text = out.recommended.ambulanceId + " has the lowest traffic-adjusted ETA (" +
                       oneDecimal(out.recommended.estimatedMinutes) + " min over " +
                       oneDecimal(out.recommended.distanceKm) + " km).";
    if (out.candidates.size() > 1) {
        const AmbulanceCandidate& second = out.candidates[1];
        text += " Next best: " + second.ambulanceId + " at " + oneDecimal(second.estimatedMinutes) + " min.";
    }
    if (out.tieBreak == "distance") {
        text += " The ETAs were tied, so the shorter route distance decided.";
    } else if (out.tieBreak == "ambulanceId") {
        text += " ETA and distance were tied, so the lowest ambulance id decided.";
    }
    if (out.trafficChangedWinner) {
        text += " " + out.closestByDistanceId + " is physically closer (" +
                oneDecimal(closest->shortestDistanceKm) + " km), but traffic makes its route slower.";
    } else if (out.recommended.worstTraffic != TrafficLevel::Clear) {
        text += " The route crosses " + trafficLevelToString(out.recommended.worstTraffic) +
                " traffic, but every alternative is slower.";
    }
    for (const ExcludedAmbulance& item : out.excluded) {
        if (item.reason == kExcludedBlocked) {
            text += " " + item.ambulanceId + " is excluded: every route is blocked.";
        }
    }
    out.explanation = text;

    // The REAL Dijkstra trace of the winner's route (for the visualisation).
    findPath(graph_, graph_.indexOf(out.recommended.baseLocationId), incidentIndex, &traffic_, &out.trace);
    return OpResult::success();
}

OpResult DispatchManager::confirmAssignment(const std::string& emergencyId,
                                            const std::string& ambulanceId, Emergency& updated) {
    // ---- validate everything BEFORE changing anything ----
    const Emergency* target = nullptr;
    const OpResult check = requireNextPending(emergencyId, target);
    if (!check.ok) {
        return check;
    }

    Ambulance* ambulance = findAmbulanceMutable(ambulanceId);
    if (ambulance == nullptr) {
        return OpResult::failure(errors::kAmbulanceNotFound,
                                 "Ambulance '" + ambulanceId + "' does not exist.");
    }
    if (ambulance->status == AmbulanceStatus::Busy) {
        return OpResult::failure(errors::kAmbulanceBusy,
                                 "Ambulance '" + ambulanceId + "' is busy and cannot be assigned.");
    }

    // The server computes the route itself; it never trusts a client's numbers.
    const PathResult path = findPath(graph_, graph_.indexOf(ambulance->baseLocationId),
                                     graph_.indexOf(target->locationId), &traffic_, nullptr);
    if (!path.reachable) {
        return OpResult::failure(errors::kAmbulanceUnreachable,
                                 "Ambulance '" + ambulanceId + "' cannot reach the emergency by road "
                                 "(no route, or every route is blocked by traffic).");
    }

    // ---- apply the change ----
    const std::optional<Emergency> removed = queue_.extractNext();  // leaves the heap
    if (!removed.has_value() || removed->id != emergencyId) {
        return OpResult::failure(errors::kInconsistentData, "The emergency queue is inconsistent.");
    }

    Emergency& record = emergencies_[emergencyIndex_.at(emergencyId)];
    record.status = EmergencyStatus::Assigned;
    record.assignedAmbulanceId = ambulance->id;
    record.ambulanceDistanceKm = path.distanceKm;
    record.ambulanceRoute = locationIdsOf(path.path);
    record.ambulanceEtaMinutes = etaFromCost(path.costKm);
    record.ambulanceLegMinutes = legMinutesOf(path);
    record.dispatchedAt = now();

    ambulance->status = AmbulanceStatus::Busy;
    ambulance->currentEmergencyId = record.id;

    updated = record;
    return OpResult::success();
}

OpResult DispatchManager::hospitalOptions(const std::string& emergencyId,
                                          std::vector<HospitalOption>& out) const {
    out.clear();
    const Emergency* emergency = findEmergency(emergencyId);
    if (emergency == nullptr) {
        return OpResult::failure(errors::kEmergencyNotFound,
                                 "Emergency '" + emergencyId + "' does not exist.");
    }

    const int incidentIndex = graph_.indexOf(emergency->locationId);
    for (const Hospital& hospital : hospitals_) {
        HospitalOption option;
        option.hospitalId = hospital.id;
        option.name = hospital.name;
        option.locationId = hospital.locationId;
        option.specialties = hospital.specialties;
        option.eligible = hospitalSupports(hospital, emergency->emergencyType);

        // Filter by medical suitability BEFORE running Dijkstra. An unsuitable
        // hospital is never ranked or recommended for this emergency.
        if (option.eligible) {
            const PathResult path = findPath(graph_, incidentIndex, graph_.indexOf(hospital.locationId),
                                             &traffic_, nullptr);
            if (path.reachable) {
                option.reachable = true;
                option.distanceKm = path.distanceKm;
                option.estimatedMinutes = etaFromCost(path.costKm);
                option.routeLocationIds = locationIdsOf(path.path);
                option.fare = calculateFare(option.distanceKm, option.estimatedMinutes);
            }
        }
        out.push_back(option);
    }

    // Reachable hospitals first (nearest first), unreachable ones last.
    std::sort(out.begin(), out.end(), [](const HospitalOption& left, const HospitalOption& right) {
        if (left.eligible != right.eligible) return left.eligible;
        if (left.reachable != right.reachable) {
            return left.reachable;
        }
        if (left.reachable) {
            const long long leftEta = distanceKey(left.estimatedMinutes);
            const long long rightEta = distanceKey(right.estimatedMinutes);
            if (leftEta != rightEta) {
                return leftEta < rightEta;
            }
            const long long leftKey = distanceKey(left.distanceKm);
            const long long rightKey = distanceKey(right.distanceKm);
            if (leftKey != rightKey) {
                return leftKey < rightKey;
            }
        }
        return left.hospitalId < right.hospitalId;
    });
    return OpResult::success();
}

OpResult DispatchManager::selectHospital(const std::string& emergencyId,
                                         const std::string& hospitalId, Emergency& updated) {
    const Emergency* emergency = findEmergency(emergencyId);
    if (emergency == nullptr) {
        return OpResult::failure(errors::kEmergencyNotFound,
                                 "Emergency '" + emergencyId + "' does not exist.");
    }
    if (emergency->status != EmergencyStatus::Assigned) {
        return OpResult::failure(errors::kInvalidState,
                                 "A hospital can only be selected while the emergency is Assigned "
                                 "(it is " + statusToString(emergency->status) + ").");
    }
    const Hospital* hospital = findHospital(hospitalId);
    if (hospital == nullptr) {
        return OpResult::failure(errors::kHospitalNotFound,
                                 "Hospital '" + hospitalId + "' does not exist.");
    }
    if (!hospitalSupports(*hospital, emergency->emergencyType)) {
        return OpResult::failure(errors::kHospitalUnsuitable,
                                 "Hospital '" + hospitalId + "' does not support " +
                                     emergency->emergencyType + " emergencies.");
    }

    const PathResult path = findPath(graph_, graph_.indexOf(emergency->locationId),
                                     graph_.indexOf(hospital->locationId), &traffic_, nullptr);
    if (!path.reachable) {
        return OpResult::failure(errors::kHospitalUnreachable,
                                 "Hospital '" + hospitalId + "' cannot be reached from the emergency by road "
                                 "(no route, or every route is blocked by traffic).");
    }

    Emergency& record = emergencies_[emergencyIndex_.at(emergencyId)];
    record.hospitalId = hospital->id;
    record.hospitalDistanceKm = path.distanceKm;
    record.hospitalRoute = locationIdsOf(path.path);
    record.hospitalEtaMinutes = etaFromCost(path.costKm);
    record.hospitalLegMinutes = legMinutesOf(path);
    const FareBreakdown fare = calculateFare(path.distanceKm, record.hospitalEtaMinutes);
    record.hospitalFareBasePkr = fare.basePkr;
    record.hospitalFareDistancePkr = fare.distancePkr;
    record.hospitalFareTimePkr = fare.timePkr;
    record.hospitalFareTotalPkr = fare.totalPkr;
    updated = record;
    return OpResult::success();
}

OpResult DispatchManager::updateStatus(const std::string& emergencyId, EmergencyStatus target,
                                       Emergency& updated) {
    const Emergency* emergency = findEmergency(emergencyId);
    if (emergency == nullptr) {
        return OpResult::failure(errors::kEmergencyNotFound,
                                 "Emergency '" + emergencyId + "' does not exist.");
    }
    const EmergencyStatus current = emergency->status;

    switch (current) {
        case EmergencyStatus::Pending:
            return OpResult::failure(errors::kInvalidTransition,
                                     "A Pending emergency can only become Assigned by confirming "
                                     "an ambulance (dispatch confirmation).");

        case EmergencyStatus::Assigned:
            if (target != EmergencyStatus::EnRoute) {
                return OpResult::failure(errors::kInvalidTransition,
                                         "An Assigned emergency can only become En Route (not " +
                                             statusToString(target) + ").");
            }
            if (emergency->hospitalId.empty()) {
                return OpResult::failure(errors::kHospitalRequired,
                                         "Select a destination hospital before starting the trip.");
            }
            {
                const Hospital* destination = findHospital(emergency->hospitalId);
                if (destination == nullptr || !hospitalSupports(*destination, emergency->emergencyType)) {
                    return OpResult::failure(errors::kHospitalUnsuitable,
                                             "The selected destination does not support " +
                                                 emergency->emergencyType + " emergencies. Select a suitable hospital.");
                }
            }
            break;

        case EmergencyStatus::EnRoute:
            if (target != EmergencyStatus::Completed) {
                return OpResult::failure(errors::kInvalidTransition,
                                         "An En Route emergency can only become Completed (not " +
                                             statusToString(target) + ").");
            }
            break;

        case EmergencyStatus::Completed:
            return OpResult::failure(errors::kInvalidTransition,
                                     "A Completed emergency can not change status.");
    }

    // The transition is allowed: apply it.
    Emergency& record = emergencies_[emergencyIndex_.at(emergencyId)];
    record.status = target;

    if (target == EmergencyStatus::EnRoute) {
        record.tripStartedAt = now();
        record.tripStartSimMinutes = simulationMinutes();  // the trip clock starts here
    }
    if (target == EmergencyStatus::Completed) {
        record.completedAt = now();
        releaseAmbulanceOf(record);
    }
    updated = record;
    return OpResult::success();
}

// The ambulance becomes Available again at its base.
void DispatchManager::releaseAmbulanceOf(Emergency& record) {
    Ambulance* ambulance = findAmbulanceMutable(record.assignedAmbulanceId);
    if (ambulance != nullptr) {
        ambulance->status = AmbulanceStatus::Available;
        ambulance->currentEmergencyId.clear();
    }
}

OpResult DispatchManager::findRoute(const std::string& fromId, const std::string& toId,
                                    RouteInfo& out) const {
    out = RouteInfo();
    const int fromIndex = graph_.indexOf(fromId);
    const int toIndex = graph_.indexOf(toId);
    if (fromIndex < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + fromId + "'.");
    }
    if (toIndex < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + toId + "'.");
    }

    out.fromLocationId = fromId;
    out.toLocationId = toId;
    const PathResult path = findPath(graph_, fromIndex, toIndex, &traffic_, nullptr);
    if (path.reachable) {
        out.reachable = true;
        out.distanceKm = path.distanceKm;
        out.estimatedMinutes = etaFromCost(path.costKm);
        out.routeLocationIds = locationIdsOf(path.path);
    }
    return OpResult::success();
}

OpResult DispatchManager::dijkstraTrace(const std::string& fromId, const std::string& toId,
                                        RouteTrace& out) const {
    out = RouteTrace();
    const int fromIndex = graph_.indexOf(fromId);
    const int toIndex = graph_.indexOf(toId);
    if (fromIndex < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + fromId + "'.");
    }
    if (toIndex < 0) {
        return OpResult::failure(errors::kUnknownLocation, "Unknown location id '" + toId + "'.");
    }
    out.fromLocationId = fromId;
    out.toLocationId = toId;
    const PathResult path = findPath(graph_, fromIndex, toIndex, &traffic_, &out.trace);
    if (path.reachable) {
        out.reachable = true;
        out.distanceKm = path.distanceKm;
        out.costKm = path.costKm;
        out.estimatedMinutes = etaFromCost(path.costKm);
        out.routeLocationIds = locationIdsOf(path.path);
        out.segments = segmentsOf(path);
    }
    return OpResult::success();
}

// ---------------------------------------------------------------------------
// Simulated trips
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// The simulation clock
// ---------------------------------------------------------------------------

// simulated minutes = what was accumulated at the last sync + (real seconds since then) x timeScale / 60.
// A paused clock adds nothing. A real clock that jumps backwards adds nothing (never negative).
double DispatchManager::simulationMinutes() const {
    if (paused_) {
        return simMinutes_;
    }
    const double realSeconds = std::max(0.0, static_cast<double>(nowMs() - lastRealMs_)) / 1000.0;
    return simMinutes_ + realSeconds * timeScale_ / 60.0;
}

// Folds the time that has passed into simMinutes_. Called BEFORE anything that changes the speed
// or the paused state, so earlier progress is always counted with the OLD speed.
void DispatchManager::syncClock() {
    simMinutes_ = simulationMinutes();
    lastRealMs_ = nowMs();
}

void DispatchManager::pauseSimulation() {
    syncClock();
    paused_ = true;
}

void DispatchManager::resumeSimulation() {
    syncClock();  // (a paused clock adds nothing)
    paused_ = false;
}

// ---------------------------------------------------------------------------
// Simulated trips
// ---------------------------------------------------------------------------

// Minutes needed for each road of a route, with the traffic that applies RIGHT NOW.
std::vector<double> DispatchManager::legMinutesOf(const PathResult& path) const {
    std::vector<double> minutes;
    for (const RouteSegment& segment : segmentsOf(path)) {
        minutes.push_back(segment.distanceKm * trafficMultiplier(segment.traffic) /
                          assumedSpeedKmh_ * 60.0);
    }
    return minutes;
}

// Where is the ambulance after `elapsedInLeg` minutes of a leg that lasts `legEta` minutes?
// We walk along the roads of the route, subtracting each road's minutes, until the time runs out.
TripPosition DispatchManager::positionOnLeg(const std::string& legName,
                                            const std::vector<std::string>& route,
                                            const std::vector<double>& legMinutes, double legEta,
                                            double elapsedInLeg) const {
    TripPosition position;
    position.leg = legName;
    if (route.empty()) {
        return position;
    }
    if (route.size() == 1) {  // nothing to drive
        position.atLocationId = route.front();
        position.fromLocationId = route.front();
        position.toLocationId = route.front();
        position.fraction = 1.0;
        return position;
    }

    // Minutes per road. Old saved data has none: share legEta by road length instead.
    const std::size_t roads = route.size() - 1;
    std::vector<double> minutes = legMinutes;
    double total = 0.0;
    for (double m : minutes) total += m;
    if (minutes.size() != roads || !(total > 0.0)) {
        minutes.assign(roads, 0.0);
        total = 0.0;
        for (std::size_t i = 0; i < roads; ++i) {
            for (const Road& road : graph_.roadsFrom(graph_.indexOf(route[i]))) {
                if (graph_.idOf(road.to) == route[i + 1]) minutes[i] = road.distanceKm;
            }
            total += minutes[i];
        }
    }
    // Scale so the roads add up exactly to the leg's ETA.
    const double scale = total > 0.0 ? legEta / total : 0.0;

    double remaining = std::max(0.0, elapsedInLeg);
    for (std::size_t i = 0; i < roads; ++i) {
        const double roadMinutes = minutes[i] * scale;
        position.segmentIndex = static_cast<int>(i);
        position.fromLocationId = route[i];
        position.toLocationId = route[i + 1];
        if (remaining < roadMinutes) {
            position.fraction = roadMinutes > 0.0 ? remaining / roadMinutes : 1.0;
            if (i == 0 && remaining <= 0.0) position.atLocationId = route[0];
            return position;
        }
        remaining -= roadMinutes;
    }
    // The leg is finished: the ambulance is at the last node.
    position.fraction = 1.0;
    position.atLocationId = route.back();
    return position;
}

TripProgress DispatchManager::tripProgress(const Emergency& emergency) const {
    TripProgress progress;
    progress.paused = paused_;
    const double toIncident = emergency.ambulanceEtaMinutes;
    const double toHospital = emergency.hospitalEtaMinutes;
    progress.totalMinutes = toIncident + kPickupDwellMinutes + toHospital;

    if (emergency.status == EmergencyStatus::Pending) {
        return progress;  // no ambulance yet: phase and position stay empty
    }
    if (emergency.status == EmergencyStatus::Completed) {
        progress.phase = "Completed";
        progress.percent = 100.0;
        progress.elapsedMinutes = progress.totalMinutes;
        progress.position = positionOnLeg("hospital", emergency.hospitalRoute,
                                          emergency.hospitalLegMinutes, toHospital, toHospital);
        return progress;
    }
    if (emergency.status != EmergencyStatus::EnRoute || emergency.tripStartedAt <= 0) {
        // Assigned: the ambulance is still at its base.
        progress.phase = "NotStarted";
        progress.position = positionOnLeg("ambulance", emergency.ambulanceRoute,
                                          emergency.ambulanceLegMinutes, toIncident, 0.0);
        return progress;
    }

    progress.elapsedMinutes = std::max(0.0, simulationMinutes() - emergency.tripStartSimMinutes);
    if (progress.elapsedMinutes >= progress.totalMinutes) {
        progress.elapsedMinutes = progress.totalMinutes;
        progress.percent = 100.0;
    } else {
        progress.percent = progress.totalMinutes > 0.0
                               ? progress.elapsedMinutes / progress.totalMinutes * 100.0 : 100.0;
    }
    progress.remainingMinutes = progress.totalMinutes - progress.elapsedMinutes;

    const double elapsed = progress.elapsedMinutes;
    if (elapsed < toIncident) {
        progress.phase = "ToIncident";
        progress.position = positionOnLeg("ambulance", emergency.ambulanceRoute,
                                          emergency.ambulanceLegMinutes, toIncident, elapsed);
    } else if (elapsed < toIncident + kPickupDwellMinutes) {
        progress.phase = "AtIncident";   // arrived: the patient is being picked up
        progress.position = positionOnLeg("ambulance", emergency.ambulanceRoute,
                                          emergency.ambulanceLegMinutes, toIncident, toIncident);
    } else {
        progress.phase = "ToHospital";
        progress.position = positionOnLeg("hospital", emergency.hospitalRoute,
                                          emergency.hospitalLegMinutes, toHospital,
                                          elapsed - toIncident - kPickupDwellMinutes);
    }
    return progress;
}

int DispatchManager::advanceTrips() {
    syncClock();
    int completed = 0;
    for (Emergency& record : emergencies_) {
        if (record.status != EmergencyStatus::EnRoute) {
            continue;
        }
        const TripProgress progress = tripProgress(record);
        if (progress.percent >= 100.0) {
            record.status = EmergencyStatus::Completed;
            record.completedAt = now();
            releaseAmbulanceOf(record);
            ++completed;
        }
    }
    return completed;
}

OpResult DispatchManager::setTimeScale(double scale) {
    if (!std::isfinite(scale) || scale < kMinTimeScale || scale > kMaxTimeScale) {
        return OpResult::failure(errors::kInvalidField,
                                 "The simulation speed must be between " +
                                     oneDecimal(kMinTimeScale) + " and " + oneDecimal(kMaxTimeScale) + ".");
    }
    syncClock();  // progress so far was made at the OLD speed: keep it
    timeScale_ = scale;
    return OpResult::success();
}

// ---------------------------------------------------------------------------
// Simulated traffic
// ---------------------------------------------------------------------------

TrafficLevel DispatchManager::trafficOnRoad(int edgeId) const { return trafficOf(traffic_, edgeId); }

OpResult DispatchManager::setTraffic(int edgeId, TrafficLevel level) {
    if (edgeId < 0 || static_cast<std::size_t>(edgeId) >= graph_.roadCount()) {
        return OpResult::failure(errors::kRoadNotFound, "Road " + std::to_string(edgeId) + " does not exist.");
    }
    if (!isValidTrafficLevel(level)) {
        return OpResult::failure(errors::kInvalidTraffic, "Traffic must be Clear, Moderate, Heavy or Blocked.");
    }
    traffic_[static_cast<std::size_t>(edgeId)] = level;
    return OpResult::success();
}

OpResult DispatchManager::setTrafficBetween(const std::string& fromId, const std::string& toId,
                                            TrafficLevel level) {
    const int edgeId = graph_.edgeIdBetween(graph_.indexOf(fromId), graph_.indexOf(toId));
    if (edgeId < 0) {
        return OpResult::failure(errors::kRoadNotFound,
                                 "There is no road between '" + fromId + "' and '" + toId + "'.");
    }
    return setTraffic(edgeId, level);
}

OpResult DispatchManager::applyTrafficPreset(const std::string& presetName) {
    std::string name = presetName;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const std::size_t roads = graph_.roadCount();
    if (name == "clear") {
        resetTraffic();
    } else if (name == "moderate") {
        traffic_.assign(roads, TrafficLevel::Moderate);
    } else if (name == "heavy") {
        traffic_.assign(roads, TrafficLevel::Heavy);
    } else if (name == "rush_hour") {
        // A FIXED pattern (so a demo can be repeated): road number mod 4.
        for (std::size_t edge = 0; edge < roads; ++edge) {
            static const TrafficLevel pattern[4] = {TrafficLevel::Heavy, TrafficLevel::Moderate,
                                                    TrafficLevel::Clear, TrafficLevel::Moderate};
            traffic_[edge] = pattern[edge % 4];
        }
    } else if (name.rfind("schedule:", 0) == 0) {
        // "schedule:weekday:18" or "schedule:weekend:15": simulated Quetta traffic for a day type and hour.
        // Heavy: weekdays 8 AM and 5-8 PM, weekends 3-9 PM. Clear: 11 PM-6 AM. Moderate otherwise (10 AM-1 PM included).
        const std::size_t split = name.find(':', 9);
        if (split == std::string::npos) {
            return OpResult::failure(errors::kInvalidField, "Use schedule:weekday:<hour> or schedule:weekend:<hour>.");
        }
        const std::string day = name.substr(9, split - 9);
        int hour = -1;
        try { hour = std::stoi(name.substr(split + 1)); } catch (...) { hour = -1; }
        if ((day != "weekday" && day != "weekend") || hour < 0 || hour > 23) {
            return OpResult::failure(errors::kInvalidField, "Use schedule:weekday:<hour> or schedule:weekend:<hour> with an hour from 0 to 23.");
        }
        const bool weekend = day == "weekend";
        const bool heavy = weekend ? (hour >= 15 && hour <= 20) : (hour == 8 || (hour >= 17 && hour <= 19));
        const bool calm = hour >= 23 || hour <= 5;
        // Roads are not all equally busy: a fixed pattern (road number mod 4) keeps the demo repeatable and lets routes change.
        static const TrafficLevel heavyPattern[4] = {TrafficLevel::Heavy, TrafficLevel::Heavy, TrafficLevel::Moderate, TrafficLevel::Heavy};
        static const TrafficLevel moderatePattern[4] = {TrafficLevel::Moderate, TrafficLevel::Moderate, TrafficLevel::Clear, TrafficLevel::Moderate};
        for (std::size_t edge = 0; edge < roads; ++edge) {
            traffic_[edge] = calm ? TrafficLevel::Clear : heavy ? heavyPattern[edge % 4] : moderatePattern[edge % 4];
        }
    } else {
        return OpResult::failure(errors::kInvalidField,
                                 "Unknown traffic preset '" + presetName +
                                     "'. Use clear, moderate, heavy or rush_hour.");
    }
    return OpResult::success();
}

void DispatchManager::resetTraffic() { traffic_.assign(graph_.roadCount(), TrafficLevel::Clear); }

// ---------------------------------------------------------------------------
// Read access
// ---------------------------------------------------------------------------

const Graph& DispatchManager::graph() const { return graph_; }
const std::vector<Ambulance>& DispatchManager::ambulances() const { return ambulances_; }
const std::vector<Hospital>& DispatchManager::hospitals() const { return hospitals_; }
double DispatchManager::assumedSpeedKmh() const { return assumedSpeedKmh_; }

const Ambulance* DispatchManager::findAmbulance(const std::string& ambulanceId) const {
    for (const Ambulance& ambulance : ambulances_) {
        if (ambulance.id == ambulanceId) {
            return &ambulance;
        }
    }
    return nullptr;
}

Ambulance* DispatchManager::findAmbulanceMutable(const std::string& ambulanceId) {
    for (Ambulance& ambulance : ambulances_) {
        if (ambulance.id == ambulanceId) {
            return &ambulance;
        }
    }
    return nullptr;
}

const Hospital* DispatchManager::findHospital(const std::string& hospitalId) const {
    for (const Hospital& hospital : hospitals_) {
        if (hospital.id == hospitalId) {
            return &hospital;
        }
    }
    return nullptr;
}

DashboardStats DispatchManager::stats() const {
    DashboardStats result;
    result.totalEmergencies = static_cast<int>(emergencies_.size());
    for (const Emergency& emergency : emergencies_) {
        switch (emergency.status) {
            case EmergencyStatus::Pending:   ++result.pending; break;
            case EmergencyStatus::Assigned:  ++result.assigned; break;
            case EmergencyStatus::EnRoute:   ++result.enRoute; break;
            case EmergencyStatus::Completed: ++result.completed; break;
        }
    }
    for (const Ambulance& ambulance : ambulances_) {
        if (ambulance.status == AmbulanceStatus::Available) {
            ++result.ambulancesAvailable;
        } else {
            ++result.ambulancesBusy;
        }
    }
    result.hospitals = static_cast<int>(hospitals_.size());
    result.locations = static_cast<int>(graph_.vertexCount());
    result.roads = static_cast<int>(graph_.roadCount());
    for (TrafficLevel level : traffic_) {
        if (level == TrafficLevel::Moderate) ++result.roadsModerate;
        if (level == TrafficLevel::Heavy) ++result.roadsHeavy;
        if (level == TrafficLevel::Blocked) ++result.roadsBlocked;
    }
    return result;
}

// ---------------------------------------------------------------------------
// Persistence support
// ---------------------------------------------------------------------------

StateSnapshot DispatchManager::exportState() const {
    StateSnapshot snapshot;
    snapshot.nextSequence = queue_.nextSequence();
    snapshot.emergencies = emergencies_;
    snapshot.timeScale = timeScale_;
    snapshot.simMinutes = simulationMinutes();
    snapshot.paused = paused_;
    snapshot.savedAtMillis = nowMs();
    for (std::size_t edge = 0; edge < traffic_.size(); ++edge) {
        if (traffic_[edge] != TrafficLevel::Clear) {
            snapshot.traffic.push_back(TrafficEntry{graph_.idOf(graph_.edgeEndA(static_cast<int>(edge))),
                                                    graph_.idOf(graph_.edgeEndB(static_cast<int>(edge))),
                                                    traffic_[edge]});
        }
    }
    return snapshot;
}

OpResult DispatchManager::importState(const StateSnapshot& snapshot) {
    const auto inconsistent = [](const std::string& detail) {
        return OpResult::failure(errors::kInconsistentData, "Saved state is not consistent: " + detail);
    };

    if (snapshot.nextSequence < kFirstSequenceNumber) {
        return inconsistent("invalid sequence counter.");
    }
    if (!std::isfinite(snapshot.timeScale) || snapshot.timeScale < kMinTimeScale ||
        snapshot.timeScale > kMaxTimeScale) {
        return inconsistent("invalid simulation speed.");
    }
    for (const Emergency& record : snapshot.emergencies) {
        for (double m : record.ambulanceLegMinutes) if (!std::isfinite(m) || m < 0.0) return inconsistent("invalid road minutes.");
        for (double m : record.hospitalLegMinutes) if (!std::isfinite(m) || m < 0.0) return inconsistent("invalid road minutes.");
    }
    if (!std::isfinite(snapshot.simMinutes) || snapshot.simMinutes < 0.0) {
        return inconsistent("invalid simulation clock.");
    }
    TrafficMap loadedTraffic(graph_.roadCount(), TrafficLevel::Clear);
    for (const TrafficEntry& entry : snapshot.traffic) {
        const int edgeId = graph_.edgeIdBetween(graph_.indexOf(entry.fromId), graph_.indexOf(entry.toId));
        if (edgeId < 0 || !isValidTrafficLevel(entry.level)) {
            return inconsistent("a traffic entry refers to an unknown road or level.");
        }
        loadedTraffic[static_cast<std::size_t>(edgeId)] = entry.level;
    }

    // 1. Validate every emergency on a COPY. Nothing is changed yet.
    std::vector<Emergency> loaded = snapshot.emergencies;
    std::sort(loaded.begin(), loaded.end(),
              [](const Emergency& a, const Emergency& b) { return a.sequence < b.sequence; });

    std::unordered_set<std::string> seenIds;
    std::unordered_set<std::string> ambulancesInUse;

    const auto routeIsValid = [this](const std::vector<std::string>& route) {
        for (const std::string& locationId : route) {
            if (!graph_.hasVertex(locationId)) return false;
        }
        // Saved routes from the previous 18-road demonstration graph must not
        // survive a migration to the real directed OSM graph unless every hop
        // is still a traversable road in the new graph.
        for (std::size_t i = 1; i < route.size(); ++i) {
            const int from = graph_.indexOf(route[i - 1]);
            const int to = graph_.indexOf(route[i]);
            if (graph_.edgeIdBetween(from, to) < 0) return false;
        }
        return true;
    };

    for (const Emergency& emergency : loaded) {
        if (!isValidPriority(emergency.priority)) {
            return inconsistent("an emergency has an invalid priority.");
        }
        if (emergency.sequence < kFirstSequenceNumber ||
            emergency.sequence >= snapshot.nextSequence) {
            return inconsistent("an emergency has a sequence number outside the allowed range.");
        }
        if (emergency.id != makeEmergencyId(emergency.sequence)) {
            return inconsistent("an emergency id does not match its sequence number.");
        }
        if (!seenIds.insert(emergency.id).second) {
            return inconsistent("duplicate emergency id '" + emergency.id + "'.");
        }
        if (!graph_.hasVertex(emergency.locationId)) {
            return inconsistent("emergency '" + emergency.id + "' has an unknown location.");
        }
        if (!routeIsValid(emergency.ambulanceRoute) || !routeIsValid(emergency.hospitalRoute)) {
            return inconsistent("emergency '" + emergency.id + "' has a route through unknown locations.");
        }

        if (emergency.status == EmergencyStatus::Pending) {
            if (!emergency.assignedAmbulanceId.empty() || !emergency.hospitalId.empty()) {
                return inconsistent("pending emergency '" + emergency.id + "' already has an assignment.");
            }
            continue;
        }

        // Assigned / En Route / Completed all need a real ambulance.
        if (findAmbulance(emergency.assignedAmbulanceId) == nullptr) {
            return inconsistent("emergency '" + emergency.id + "' uses an unknown ambulance.");
        }
        if (!emergency.hospitalId.empty() && findHospital(emergency.hospitalId) == nullptr) {
            return inconsistent("emergency '" + emergency.id + "' uses an unknown hospital.");
        }
        if ((emergency.status == EmergencyStatus::EnRoute ||
             emergency.status == EmergencyStatus::Completed) && emergency.hospitalId.empty()) {
            return inconsistent("emergency '" + emergency.id + "' has no hospital.");
        }
        if (isActive(emergency.status) &&
            !ambulancesInUse.insert(emergency.assignedAmbulanceId).second) {
            return inconsistent("ambulance '" + emergency.assignedAmbulanceId +
                                "' is used by two active emergencies.");
        }
    }

    // 2. Rebuild the heap from the Pending emergencies (original sequence numbers).
    EmergencyPriorityQueue rebuiltQueue;
    for (const Emergency& emergency : loaded) {
        if (emergency.status == EmergencyStatus::Pending && !rebuiltQueue.insertRestored(emergency)) {
            return inconsistent("emergency '" + emergency.id + "' could not be queued.");
        }
    }
    rebuiltQueue.advanceNextSequenceTo(snapshot.nextSequence);

    // 3. Everything is valid: commit.
    traffic_ = std::move(loadedTraffic);
    timeScale_ = snapshot.timeScale;
    paused_ = snapshot.paused;
    lastRealMs_ = nowMs();
    simMinutes_ = snapshot.simMinutes;
    // A running clock keeps counting while the server is off, like a real clock would.
    if (!paused_ && snapshot.savedAtMillis > 0) {
        simMinutes_ += std::max(0.0, static_cast<double>(nowMs() - snapshot.savedAtMillis)) / 1000.0 * timeScale_ / 60.0;
    }
    queue_ = std::move(rebuiltQueue);
    emergencies_ = std::move(loaded);
    // Older saved trips have no simulation-clock start (loaded as NaN): work it out from their
    // real start time so they continue where the old formula would have been.
    for (Emergency& record : emergencies_) {
        if (std::isnan(record.tripStartSimMinutes)) {
            record.tripStartSimMinutes = 0.0;
            if (record.status == EmergencyStatus::EnRoute && record.tripStartedAt > 0) {
                const double realSeconds = std::max(0.0, static_cast<double>(now() - record.tripStartedAt));
                record.tripStartSimMinutes = simMinutes_ - realSeconds * timeScale_ / 60.0;
            }
        }
    }
    emergencyIndex_.clear();
    for (std::size_t position = 0; position < emergencies_.size(); ++position) {
        emergencyIndex_[emergencies_[position].id] = position;
    }
    for (Ambulance& ambulance : ambulances_) {
        ambulance.status = AmbulanceStatus::Available;
        ambulance.currentEmergencyId.clear();
    }
    for (const Emergency& emergency : emergencies_) {
        if (isActive(emergency.status)) {
            Ambulance* ambulance = findAmbulanceMutable(emergency.assignedAmbulanceId);
            ambulance->status = AmbulanceStatus::Busy;  // validated above, never null
            ambulance->currentEmergencyId = emergency.id;
        }
    }
    return OpResult::success();
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

bool DispatchManager::hospitalSupports(const Hospital& hospital, const std::string& emergencyType) const {
    return std::find(hospital.specialties.begin(), hospital.specialties.end(), emergencyType) !=
           hospital.specialties.end();
}

FareBreakdown DispatchManager::calculateFare(double distanceKm, double minutes) const {
    FareBreakdown fare;
    fare.basePkr = std::round(farePolicy_.baseFarePkr);
    fare.distancePkr = std::round(distanceKm * farePolicy_.perKmPkr);
    fare.timePkr = std::round(minutes * farePolicy_.perMinutePkr);
    fare.totalPkr = fare.basePkr + fare.distancePkr + fare.timePkr;
    return fare;
}

// ETA (minutes) of a route whose traffic-adjusted cost is `costKm`.
double DispatchManager::etaFromCost(double costKm) const {
    return costKm / assumedSpeedKmh_ * 60.0;
}

std::vector<RouteSegment> DispatchManager::segmentsOf(const PathResult& path) const {
    std::vector<RouteSegment> segments;
    for (std::size_t i = 0; i + 1 < path.path.size() && i < path.edgeIds.size(); ++i) {
        RouteSegment segment;
        segment.edgeId = path.edgeIds[i];
        segment.fromLocationId = graph_.idOf(path.path[i]);
        segment.toLocationId = graph_.idOf(path.path[i + 1]);
        for (const Road& road : graph_.roadsFrom(path.path[i])) {
            if (road.edgeId == segment.edgeId) {
                segment.roadName = road.roadName;
                segment.distanceKm = road.distanceKm;
            }
        }
        segment.traffic = trafficOf(traffic_, segment.edgeId);
        segments.push_back(segment);
    }
    return segments;
}

AmbulanceCandidate DispatchManager::makeCandidate(const Ambulance& ambulance, const PathResult& fastest,
                                                  const PathResult& shortest) const {
    AmbulanceCandidate candidate;
    candidate.ambulanceId = ambulance.id;
    candidate.baseLocationId = ambulance.baseLocationId;
    candidate.distanceKm = fastest.distanceKm;
    candidate.trafficCostKm = fastest.costKm;
    candidate.estimatedMinutes = etaFromCost(fastest.costKm);
    candidate.freeFlowMinutes = etaFromCost(fastest.distanceKm);
    candidate.shortestDistanceKm = shortest.reachable ? shortest.distanceKm : fastest.distanceKm;
    candidate.routeLocationIds = locationIdsOf(fastest.path);
    candidate.segments = segmentsOf(fastest);
    for (const RouteSegment& segment : candidate.segments) {
        if (static_cast<int>(segment.traffic) > static_cast<int>(candidate.worstTraffic)) {
            candidate.worstTraffic = segment.traffic;
        }
    }
    return candidate;
}

std::vector<std::string> DispatchManager::locationIdsOf(const std::vector<int>& path) const {
    std::vector<std::string> ids;
    ids.reserve(path.size());
    for (int vertexIndex : path) {
        ids.push_back(graph_.idOf(vertexIndex));
    }
    return ids;
}

}  // namespace resq
