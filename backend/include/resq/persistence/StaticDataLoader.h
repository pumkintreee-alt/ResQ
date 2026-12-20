// StaticDataLoader.h
// ---------------------------------------------------------------------------
// Reads the FIXED data files (never changed by the running server):
//     <dataDir>/map.json         locations, roads, assumed speed
//     <dataDir>/hospitals.json   hospital records
//     <dataDir>/ambulances.json  simulated ambulance records
// and builds the Graph (using Graph::addVertex / addRoad, so every road is
// validated by the same rules as in the unit tests).
//
// If a file is missing, unreadable, not valid JSON, or contains invalid data,
// loading FAILS with a clear message (the server then refuses to start; it
// never runs with half-loaded data).
// ---------------------------------------------------------------------------
#ifndef RESQ_PERSISTENCE_STATIC_DATA_LOADER_H
#define RESQ_PERSISTENCE_STATIC_DATA_LOADER_H

#include <optional>
#include <string>
#include <vector>

#include "resq/core/Graph.h"
#include "resq/domain/Ambulance.h"
#include "resq/domain/Hospital.h"
#include "resq/domain/OpResult.h"

namespace resq {

// Extra facts about a location that the graph itself does not need (they are
// for the map display and for the "is this data verified?" warning).
struct LocationMeta {
    std::string id;
    std::string name;
    std::string type;  // Hospital, AmbulanceBase, Junction, Landmark ...
    std::optional<double> latitude;
    std::optional<double> longitude;
    bool verified = false;
    std::optional<double> roadLatitude;
    std::optional<double> roadLongitude;
    std::optional<double> snapDistanceMeters;
    std::string matchedRoadName;
    std::string matchedRoadClass;
};

struct RoadMeta {
    std::string fromId;
    std::string toId;
    double distanceKm = 0.0;
    std::string roadName;
    std::string source;
    std::string dateChecked;  // empty when not recorded
    bool verified = false;
};

struct DatasetInfo {
    std::vector<LocationMeta> locations;
    std::vector<RoadMeta> roads;
    bool allVerified = false;  // true only if EVERY location and road is verified
    std::string dataNote;
    std::string roadNetworkSource;
    std::string roadNetworkAttribution;
    std::string roadNetworkLicense;
    std::size_t roadNetworkJunctions = 0;
};

struct StaticData {
    Graph graph;
    std::vector<Ambulance> ambulances;
    std::vector<Hospital> hospitals;
    double assumedSpeedKmh = 0.0;
    FarePolicy farePolicy;
    DatasetInfo info;
};

OpResult loadStaticData(const std::string& dataDir, StaticData& out);

}  // namespace resq

#endif  // RESQ_PERSISTENCE_STATIC_DATA_LOADER_H
