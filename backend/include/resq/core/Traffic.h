// Traffic.h
// ---------------------------------------------------------------------------
// SIMULATED traffic for the road network. There is NO live traffic data in
// ResQ: every level below is chosen by the dispatcher (or a demo preset).
//
// Each road has one TrafficLevel. A level turns the road's physical length
// into a "traffic-adjusted cost":
//
//     cost (km-equivalent) = distanceKm * multiplier
//
//   Clear     x1.0   normal speed
//   Moderate  x1.5   50 % slower
//   Heavy     x2.5   much slower
//   Blocked   --     the road can not be used at all
//
// Because the assumed speed is one constant number, minimising this cost also
// minimises the travel TIME:  ETA(min) = cost / speedKmh * 60.
// ---------------------------------------------------------------------------
#ifndef RESQ_CORE_TRAFFIC_H
#define RESQ_CORE_TRAFFIC_H

#include <string>
#include <vector>

namespace resq {

enum class TrafficLevel { Clear = 0, Moderate = 1, Heavy = 2, Blocked = 3 };

inline constexpr double kModerateMultiplier = 1.5;
inline constexpr double kHeavyMultiplier = 2.5;

// Clear 1.0, Moderate 1.5, Heavy 2.5. For Blocked there is no number (the road
// is skipped); this function returns 0.0 for it and callers check isBlocked first.
double trafficMultiplier(TrafficLevel level);
bool isValidTrafficLevel(TrafficLevel level);

std::string trafficLevelToString(TrafficLevel level);
// Case-insensitive: "clear", "Moderate", "HEAVY", "blocked". False for anything else.
bool trafficLevelFromString(const std::string& text, TrafficLevel& result);

// One TrafficLevel per undirected road, indexed by Graph edge id.
// An empty vector means "every road is Clear".
using TrafficMap = std::vector<TrafficLevel>;

// Level of road `edgeId` in `traffic` (Clear when the map is empty / too short).
TrafficLevel trafficOf(const TrafficMap& traffic, int edgeId);

}  // namespace resq

#endif  // RESQ_CORE_TRAFFIC_H
