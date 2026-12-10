// Traffic.cpp
#include "resq/core/Traffic.h"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace resq {

double trafficMultiplier(TrafficLevel level) {
    switch (level) {
        case TrafficLevel::Clear:    return 1.0;
        case TrafficLevel::Moderate: return kModerateMultiplier;
        case TrafficLevel::Heavy:    return kHeavyMultiplier;
        case TrafficLevel::Blocked:  return 0.0;  // never used: blocked roads are skipped
    }
    return 1.0;
}

bool isValidTrafficLevel(TrafficLevel level) {
    const int value = static_cast<int>(level);
    return value >= static_cast<int>(TrafficLevel::Clear) &&
           value <= static_cast<int>(TrafficLevel::Blocked);
}

std::string trafficLevelToString(TrafficLevel level) {
    switch (level) {
        case TrafficLevel::Clear:    return "Clear";
        case TrafficLevel::Moderate: return "Moderate";
        case TrafficLevel::Heavy:    return "Heavy";
        case TrafficLevel::Blocked:  return "Blocked";
    }
    return "Clear";
}

bool trafficLevelFromString(const std::string& text, TrafficLevel& result) {
    std::string lower = text;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "clear")         { result = TrafficLevel::Clear;    return true; }
    if (lower == "moderate")      { result = TrafficLevel::Moderate; return true; }
    if (lower == "heavy")         { result = TrafficLevel::Heavy;    return true; }
    if (lower == "blocked")       { result = TrafficLevel::Blocked;  return true; }
    return false;
}

TrafficLevel trafficOf(const TrafficMap& traffic, int edgeId) {
    if (edgeId < 0 || static_cast<std::size_t>(edgeId) >= traffic.size()) {
        return TrafficLevel::Clear;
    }
    return traffic[static_cast<std::size_t>(edgeId)];
}

}  // namespace resq
