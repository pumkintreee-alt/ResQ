// Emergency.h
// ---------------------------------------------------------------------------
// The Emergency record, plus the two small enumerations it uses.
//
// This file contains NO algorithm. It only describes WHAT an emergency is and
// defines the single ordering rule ("which emergency is served first?").
// ---------------------------------------------------------------------------
#ifndef RESQ_DOMAIN_EMERGENCY_H
#define RESQ_DOMAIN_EMERGENCY_H

#include <string>
#include <vector>

namespace resq {

// Demonstration priority labels (NOT a medical triage standard).
// The numeric values matter: a bigger number means "more urgent".
enum class Priority {
    Low = 1,
    Medium = 2,
    High = 3
};

// Life cycle of one emergency request (see the blueprint, section 13).
enum class EmergencyStatus {
    Pending,    // waiting in the priority queue
    Assigned,   // dispatcher confirmed an ambulance
    EnRoute,    // simulated trip started
    Completed   // simulated trip finished
};

// Formatting rule for generated emergency IDs, e.g. "EM-0007".
// Kept as named constants so the format is defined in exactly one place.
inline constexpr const char* kEmergencyIdPrefix = "EM-";
inline constexpr int kEmergencyIdDigits = 4;

// The first sequence number ever handed out. 0 is reserved to mean
// "not queued yet", so real sequence numbers start at 1.
inline constexpr int kFirstSequenceNumber = 1;

struct Emergency {
    // Arrival number. Assigned by EmergencyPriorityQueue::insert(); it only
    // ever increases, so a smaller number means "arrived earlier".
    // 0 means "not queued yet".
    int sequence = 0;

    std::string id;           // e.g. "EM-0007", derived from the sequence
    std::string locationId;   // identifier of a graph vertex (the incident site)
    std::string description;  // brief, fictional description
    std::string emergencyType = "General"; // category used for hospital suitability filtering
    Priority priority = Priority::Low;
    EmergencyStatus status = EmergencyStatus::Pending;

    // Filled in when the dispatcher confirms an ambulance (empty / 0 before).
    std::string assignedAmbulanceId;
    double ambulanceDistanceKm = 0.0;            // base -> incident
    std::vector<std::string> ambulanceRoute;     // location ids, base first

    // Filled in when the dispatcher selects a destination hospital.
    std::string hospitalId;
    double hospitalDistanceKm = 0.0;             // incident -> hospital
    std::vector<std::string> hospitalRoute;      // location ids, incident first

    // SIMULATED trip lifecycle. Times are seconds since 1970 (0 = not happened yet).
    // ETAs are traffic-adjusted minutes, fixed at the moment the leg was planned.
    long long createdAt = 0;           // emergency registered
    long long dispatchedAt = 0;        // dispatcher confirmed the ambulance
    long long tripStartedAt = 0;       // status became En Route
    long long completedAt = 0;         // status became Completed
    double ambulanceEtaMinutes = 0.0;  // ambulance base -> incident
    double hospitalEtaMinutes = 0.0;   // incident -> hospital
    double hospitalFareBasePkr = 0.0;
    double hospitalFareDistancePkr = 0.0;
    double hospitalFareTimePkr = 0.0;
    double hospitalFareTotalPkr = 0.0;

    // Simulation-clock reading (in simulated minutes) when the trip started. The trip's elapsed
    // time is  simulationMinutes() - tripStartSimMinutes,  so pausing or changing the speed
    // can never make the ambulance jump.
    double tripStartSimMinutes = 0.0;   // NaN only while loading an old file (see importState)
    // Minutes spent on each road of the two routes, fixed when the route was planned
    // (so the ambulance drives slower through heavy traffic). One value per road.
    std::vector<double> ambulanceLegMinutes;
    std::vector<double> hospitalLegMinutes;
};

// THE ordering rule of the whole project:
//   1. higher priority comes first;
//   2. if priorities are equal, the smaller sequence number (earlier arrival)
//      comes first  -> this is what gives us FIFO among equals.
// Returns true when emergency `a` must be served BEFORE emergency `b`.
bool comesBefore(const Emergency& a, const Emergency& b);

// True only for Low, Medium and High. An enum class can still hold any int
// value through a cast (e.g. static_cast<Priority>(99)); such a value would
// compare as "more urgent than High", so it must never enter the queue.
bool isValidPriority(Priority priority);

// Conversions between enum values and text (for display and, later, JSON).
std::string priorityToString(Priority priority);
// Returns false (and leaves `result` untouched) if the text is not a priority
// name. Matching ignores upper/lower case.
bool priorityFromString(const std::string& text, Priority& result);
std::string statusToString(EmergencyStatus status);
// Accepts "Pending", "Assigned", "EnRoute", "En Route", "en_route", "completed"...
// (case, spaces, underscores and hyphens are ignored). Returns false if unknown.
bool statusFromString(const std::string& text, EmergencyStatus& result);

// Builds "EM-0007" from sequence 7.
// Returns an EMPTY string for sequence < kFirstSequenceNumber (such a number
// was never issued, so no valid id exists for it).
std::string makeEmergencyId(int sequence);

}  // namespace resq

#endif  // RESQ_DOMAIN_EMERGENCY_H
