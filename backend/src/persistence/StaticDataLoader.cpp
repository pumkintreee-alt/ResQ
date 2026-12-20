// StaticDataLoader.cpp
#include "resq/persistence/StaticDataLoader.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nlohmann/json.hpp"

namespace resq {

namespace {

using json = nlohmann::json;

OpResult fail(const std::string& message) {
    return OpResult::failure(errors::kInvalidField, message);
}

OpResult readJsonFile(const std::string& path, json& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return fail("Cannot open data file '" + path +
                    "'. Check that it exists (use --data to choose the data folder).");
    }
    out = json::parse(file, nullptr, false);  // false: do not throw on bad JSON
    if (out.is_discarded()) {
        return fail("Data file '" + path + "' is not valid JSON.");
    }
    if (!out.is_object()) {
        return fail("Data file '" + path + "' must contain a JSON object.");
    }
    return OpResult::success();
}

bool isPresent(const json& object, const char* key) {
    return object.contains(key) && !object.at(key).is_null();
}

// Reads a text field. If it is absent: error when `required`, otherwise `out` is left alone.
OpResult readString(const json& object, const char* key, bool required, std::string& out,
                    const std::string& context) {
    if (!isPresent(object, key)) {
        return required ? fail(context + ": field '" + key + "' is required.") : OpResult::success();
    }
    if (!object.at(key).is_string()) {
        return fail(context + ": field '" + key + "' must be text.");
    }
    out = object.at(key).get<std::string>();
    return OpResult::success();
}

OpResult readNumber(const json& object, const char* key, bool required, double& out,
                    const std::string& context) {
    if (!isPresent(object, key)) {
        return required ? fail(context + ": field '" + key + "' is required.") : OpResult::success();
    }
    if (!object.at(key).is_number()) {
        return fail(context + ": field '" + key + "' must be a number.");
    }
    out = object.at(key).get<double>();
    return OpResult::success();
}

OpResult readBool(const json& object, const char* key, bool& out, const std::string& context) {
    if (!isPresent(object, key)) {
        return OpResult::success();  // optional, defaults to false
    }
    if (!object.at(key).is_boolean()) {
        return fail(context + ": field '" + key + "' must be true or false.");
    }
    out = object.at(key).get<bool>();
    return OpResult::success();
}

const json* findArray(const json& root, const char* key) {
    if (!root.contains(key) || !root.at(key).is_array()) {
        return nullptr;
    }
    return &root.at(key);
}

OpResult readStringArray(const json& object, const char* key, std::vector<std::string>& out,
                         const std::string& context) {
    if (!isPresent(object, key)) return OpResult::success();
    if (!object.at(key).is_array()) return fail(context + ": field '" + key + "' must be an array of text values.");
    out.clear();
    for (const json& value : object.at(key)) {
        if (!value.is_string() || value.get<std::string>().empty()) {
            return fail(context + ": field '" + key + "' must contain non-empty text values.");
        }
        out.push_back(value.get<std::string>());
    }
    return OpResult::success();
}

struct OSMAnchorSnap {
    std::string locationId;
    std::string segmentId;
    std::string roadName;
    std::string highway;
    std::string direction;
    double latitude = 0.0;
    double longitude = 0.0;
    double fraction = 0.0;
    double distanceMeters = 0.0;
};

OpResult loadOsmRoadNetwork(const std::string& path, StaticData& data) {
    json root;
    OpResult status = readJsonFile(path, root);
    if (!status.ok) return status;
    std::string datasetType;
    status = readString(root, "datasetType", true, datasetType, "OSM road network");
    if (!status.ok) return status;
    if (datasetType != "RESQ_OSM_ROUTING_NETWORK") {
        return fail("OSM road network: unsupported datasetType. Expected RESQ_OSM_ROUTING_NETWORK.");
    }

    const json* nodes = findArray(root, "nodes");
    const json* segments = findArray(root, "roadSegments");
    const json* snaps = findArray(root, "anchorSnaps");
    if (!nodes || !segments || !snaps || nodes->empty() || segments->empty()) {
        return fail("OSM road network: nodes, roadSegments and anchorSnaps arrays are required.");
    }
    if (nodes->size() > 150000 || segments->size() > 200000 || snaps->size() > 1000) {
        return fail("OSM road network: dataset exceeds the supported size limits.");
    }

    std::string source, attribution, license;
    status = readString(root, "source", false, source, "OSM road network"); if (!status.ok) return status;
    status = readString(root, "attribution", false, attribution, "OSM road network"); if (!status.ok) return status;
    status = readString(root, "license", false, license, "OSM road network"); if (!status.ok) return status;
    data.info.roadNetworkSource = source.empty() ? "OpenStreetMap" : source;
    data.info.roadNetworkAttribution = attribution.empty() ? "© OpenStreetMap contributors" : attribution;
    data.info.roadNetworkLicense = license.empty() ? "ODbL 1.0" : license;

    struct NodeRecord { std::string id; double lat = 0.0; double lon = 0.0; };
    std::vector<NodeRecord> nodeRecords;
    nodeRecords.reserve(nodes->size());
    std::unordered_map<std::string, std::size_t> nodePosition;
    nodePosition.reserve(nodes->size() * 2);
    for (std::size_t i = 0; i < nodes->size(); ++i) {
        const json& item = (*nodes)[i];
        if (!item.is_object()) return fail("OSM road network: every node must be an object.");
        NodeRecord record;
        status = readString(item, "id", true, record.id, "OSM node");
        if (!status.ok) return status;
        status = readNumber(item, "latitude", true, record.lat, "OSM node " + record.id);
        if (!status.ok) return status;
        status = readNumber(item, "longitude", true, record.lon, "OSM node " + record.id);
        if (!status.ok) return status;
        if (record.id.empty() || !std::isfinite(record.lat) || !std::isfinite(record.lon) ||
            record.lat < -90.0 || record.lat > 90.0 || record.lon < -180.0 || record.lon > 180.0) {
            return fail("OSM road network: node " + record.id + " has invalid coordinates.");
        }
        if (!nodePosition.emplace(record.id, i).second) {
            return fail("OSM road network: duplicate node id " + record.id + ".");
        }
        nodeRecords.push_back(std::move(record));
    }

    std::unordered_map<std::string, std::vector<OSMAnchorSnap>> snapsBySegment;
    snapsBySegment.reserve(snaps->size());
    std::unordered_set<std::string> matchedLocations;
    for (const json& item : *snaps) {
        if (!item.is_object()) return fail("OSM anchor snap must be an object.");
        OSMAnchorSnap snap;
        status = readString(item, "locationId", true, snap.locationId, "OSM anchor snap");
        if (!status.ok) return status;
        status = readString(item, "segmentId", true, snap.segmentId, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        status = readString(item, "roadName", false, snap.roadName, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        status = readString(item, "highway", false, snap.highway, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        status = readString(item, "direction", false, snap.direction, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        status = readNumber(item, "projectedLatitude", true, snap.latitude, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        status = readNumber(item, "projectedLongitude", true, snap.longitude, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        status = readNumber(item, "segmentFraction", true, snap.fraction, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        status = readNumber(item, "distanceMeters", true, snap.distanceMeters, "OSM anchor snap " + snap.locationId);
        if (!status.ok) return status;
        if (snap.fraction < 0.0 || snap.fraction > 1.0 || snap.distanceMeters < 0.0) {
            return fail("OSM anchor snap " + snap.locationId + " has an invalid projection.");
        }
        if (!data.graph.hasVertex(snap.locationId)) {
            return fail("OSM anchor snap references unknown ResQ location " + snap.locationId + ".");
        }
        if (!matchedLocations.insert(snap.locationId).second) {
            return fail("OSM road network contains more than one snap for " + snap.locationId + ".");
        }
        snapsBySegment[snap.segmentId].push_back(snap);
        const auto meta = std::find_if(data.info.locations.begin(), data.info.locations.end(),
            [&](const LocationMeta& location) { return location.id == snap.locationId; });
        if (meta == data.info.locations.end()) return fail("OSM snap has no matching ResQ location metadata.");
        meta->roadLatitude = snap.latitude;
        meta->roadLongitude = snap.longitude;
        meta->snapDistanceMeters = snap.distanceMeters;
        meta->matchedRoadName = snap.roadName;
        meta->matchedRoadClass = snap.highway;
        const OpResult coordinateResult = data.graph.setCoordinates(snap.locationId, snap.latitude, snap.longitude);
        if (!coordinateResult.ok) return coordinateResult;
    }
    if (matchedLocations.size() != data.info.locations.size()) {
        return fail("OSM road network must contain one road projection for each of the " +
                    std::to_string(data.info.locations.size()) + " ResQ locations.");
    }

    // Add all OSM road junctions to the same graph as the 17 ResQ anchors.
    std::unordered_map<std::string, std::string> graphNodeId;
    graphNodeId.reserve(nodeRecords.size() * 2);
    for (const NodeRecord& node : nodeRecords) {
        const std::string graphId = node.id.rfind("osm:", 0) == 0 ? node.id : "osm:" + node.id;
        if (data.graph.hasVertex(graphId)) return fail("OSM node id conflicts with a ResQ location: " + graphId);
        const OpResult added = data.graph.addVertex(graphId, "OSM road junction", node.lat, node.lon);
        if (!added.ok) return added;
        graphNodeId.emplace(node.id, graphId);
    }

    struct SegmentRecord {
        std::string id, osmWayId, from, to, direction, roadName, highway;
        double distanceKm = 0.0, maxSpeedKmh = 0.0;
    };
    std::unordered_set<std::string> seenSegmentIds;
    seenSegmentIds.reserve(segments->size() * 2);
    std::size_t loadedSegments = 0;
    for (const json& item : *segments) {
        if (!item.is_object()) return fail("OSM road segment must be an object.");
        SegmentRecord segment;
        status = readString(item, "id", true, segment.id, "OSM road segment"); if (!status.ok) return status;
        const std::size_t waySeparator = segment.id.rfind(':');
        segment.osmWayId = waySeparator == std::string::npos ? segment.id : segment.id.substr(0, waySeparator);
        status = readString(item, "from", true, segment.from, "OSM segment " + segment.id); if (!status.ok) return status;
        status = readString(item, "to", true, segment.to, "OSM segment " + segment.id); if (!status.ok) return status;
        status = readString(item, "direction", true, segment.direction, "OSM segment " + segment.id); if (!status.ok) return status;
        status = readNumber(item, "distanceKm", true, segment.distanceKm, "OSM segment " + segment.id); if (!status.ok) return status;
        status = readString(item, "roadName", false, segment.roadName, "OSM segment " + segment.id); if (!status.ok) return status;
        status = readString(item, "highway", false, segment.highway, "OSM segment " + segment.id); if (!status.ok) return status;
        if (isPresent(item, "maxSpeedKmh")) {
            status = readNumber(item, "maxSpeedKmh", true, segment.maxSpeedKmh, "OSM segment " + segment.id);
            if (!status.ok) return status;
        }
        if (segment.distanceKm <= 0.0 || !std::isfinite(segment.distanceKm) ||
            (segment.direction != "both" && segment.direction != "forward" && segment.direction != "reverse")) {
            return fail("OSM segment " + segment.id + " has invalid distance or direction.");
        }
        const auto fromNode = graphNodeId.find(segment.from);
        const auto toNode = graphNodeId.find(segment.to);
        if (fromNode == graphNodeId.end() || toNode == graphNodeId.end()) {
            return fail("OSM segment " + segment.id + " references a missing junction.");
        }
        if (!seenSegmentIds.insert(segment.id).second) return fail("Duplicate OSM road segment id " + segment.id + ".");

        std::vector<OSMAnchorSnap> points = snapsBySegment[segment.id];
        std::sort(points.begin(), points.end(), [](const OSMAnchorSnap& a, const OSMAnchorSnap& b) {
            if (a.fraction != b.fraction) return a.fraction < b.fraction;
            return a.locationId < b.locationId;
        });
        std::vector<std::pair<double, std::string>> chain;
        chain.reserve(points.size() + 2);
        chain.emplace_back(0.0, fromNode->second);
        for (const OSMAnchorSnap& point : points) chain.emplace_back(point.fraction, point.locationId);
        chain.emplace_back(1.0, toNode->second);

        const bool bidirectional = segment.direction == "both";
        for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
            const double fraction = std::max(chain[i + 1].first - chain[i].first, 0.0);
            // A snap exactly at a way endpoint still needs a tiny access connector
            // so the existing ResQ anchor id remains independently addressable.
            const double pieceDistance = std::max(segment.distanceKm * fraction, 0.000001);
            const std::string roadName = segment.roadName.empty()
                ? (segment.highway.empty() ? "unnamed OSM road" : segment.highway + " road")
                : segment.roadName;
            OpResult added;
            if (segment.direction == "reverse") {
                added = data.graph.addDirectedRoad(chain[i + 1].second, chain[i].second,
                    pieceDistance, roadName, segment.highway, segment.maxSpeedKmh, bidirectional, true,
                    segment.osmWayId);
            } else {
                added = data.graph.addDirectedRoad(chain[i].second, chain[i + 1].second,
                    pieceDistance, roadName, segment.highway, segment.maxSpeedKmh, bidirectional, true,
                    segment.osmWayId);
            }
            if (!added.ok) return fail("OSM segment " + segment.id + ": " + added.message);
        }
        ++loadedSegments;
    }

    data.info.roads.clear(); // road metadata is stored in Graph, indexed by edge id
    data.info.roadNetworkJunctions = nodeRecords.size();
    data.info.allVerified = false; // OSM road geometry is mapped data; ResQ anchor access is still unverified
    data.info.dataNote = "Road junctions and road segments are derived from OpenStreetMap (" +
        std::to_string(nodeRecords.size()) + " junctions, " + std::to_string(loadedSegments) +
        " segments). ResQ location coordinates and road access are not yet field-verified. "
        "Road speed limits are used only when explicitly mapped; otherwise the simulation's assumed speed applies.";
    return OpResult::success();
}

OpResult loadMap(const std::string& path, StaticData& data) {
    json root;
    OpResult status = readJsonFile(path, root);
    if (!status.ok) return status;

    // --- simulation settings (the assumed speed is DATA, not hard-coded) ---
    if (!root.contains("simulation") || !root.at("simulation").is_object()) {
        return fail("map.json: the 'simulation' object is required.");
    }
    double speed = 0.0;
    status = readNumber(root.at("simulation"), "assumedAverageSpeedKmh", true, speed,
                        "map.json simulation");
    if (!status.ok) return status;
    if (!std::isfinite(speed) || speed <= 0.0) {
        return fail("map.json simulation: 'assumedAverageSpeedKmh' must be a positive number.");
    }
    data.assumedSpeedKmh = speed;

    status = readString(root, "dataNote", false, data.info.dataNote, "map.json");
    if (!status.ok) return status;

    // --- locations ---
    const json* locations = findArray(root, "locations");
    if (locations == nullptr) return fail("map.json: the 'locations' array is required.");

    std::size_t number = 0;
    bool everythingVerified = true;
    for (const json& item : *locations) {
        ++number;
        const std::string context = "map.json location #" + std::to_string(number);
        if (!item.is_object()) return fail(context + " must be an object.");

        LocationMeta meta;
        meta.type = "Location";
        status = readString(item, "id", true, meta.id, context);
        if (!status.ok) return status;
        status = readString(item, "name", true, meta.name, context);
        if (!status.ok) return status;
        status = readString(item, "type", false, meta.type, context);
        if (!status.ok) return status;
        status = readBool(item, "verified", meta.verified, context);
        if (!status.ok) return status;

        const bool hasLatitude = isPresent(item, "latitude");
        const bool hasLongitude = isPresent(item, "longitude");
        if (hasLatitude != hasLongitude) {
            return fail(context + ": give both latitude and longitude, or neither.");
        }
        if (hasLatitude) {
            double latitude = 0.0;
            double longitude = 0.0;
            status = readNumber(item, "latitude", true, latitude, context);
            if (!status.ok) return status;
            status = readNumber(item, "longitude", true, longitude, context);
            if (!status.ok) return status;
            if (!(latitude >= -90.0 && latitude <= 90.0) ||
                !(longitude >= -180.0 && longitude <= 180.0)) {
                return fail(context + ": latitude/longitude are out of range.");
            }
            meta.latitude = latitude;
            meta.longitude = longitude;
        }

        const OpResult added = data.graph.addVertex(meta.id, meta.name);
        if (!added.ok) return fail(context + ": " + added.message);

        everythingVerified = everythingVerified && meta.verified;
        data.info.locations.push_back(meta);
    }

    // An optional OSM network replaces the old 18-edge demonstration graph.
    // The file is deliberately separate from map.json because it contains the
    // full routable road graph; locations remain the 17 named ResQ anchors.
    if (isPresent(root, "roadNetworkFile")) {
        std::string roadNetworkFile;
        status = readString(root, "roadNetworkFile", true, roadNetworkFile, "map.json");
        if (!status.ok) return status;
        const std::filesystem::path fileName(roadNetworkFile);
        if (fileName.empty() || fileName.has_parent_path() || fileName.filename().string() != roadNetworkFile) {
            return fail("map.json: 'roadNetworkFile' must be a file name inside the data folder.");
        }
        return loadOsmRoadNetwork((std::filesystem::path(path).parent_path() / fileName).string(), data);
    }

    // --- roads (legacy / small simulation graph) ---
    const json* roads = findArray(root, "roads");
    if (roads == nullptr) return fail("map.json: the 'roads' array is required.");

    number = 0;
    for (const json& item : *roads) {
        ++number;
        const std::string context = "map.json road #" + std::to_string(number);
        if (!item.is_object()) return fail(context + " must be an object.");

        RoadMeta meta;
        status = readString(item, "from", true, meta.fromId, context);
        if (!status.ok) return status;
        status = readString(item, "to", true, meta.toId, context);
        if (!status.ok) return status;
        status = readNumber(item, "distanceKm", true, meta.distanceKm, context);
        if (!status.ok) return status;
        status = readString(item, "roadName", false, meta.roadName, context);
        if (!status.ok) return status;
        status = readString(item, "source", false, meta.source, context);
        if (!status.ok) return status;
        status = readString(item, "dateChecked", false, meta.dateChecked, context);
        if (!status.ok) return status;
        status = readBool(item, "verified", meta.verified, context);
        if (!status.ok) return status;

        // Graph::addRoad rejects unknown ends, self-loops, duplicates and any
        // distance that is not a finite number > 0.
        const OpResult added = data.graph.addRoad(meta.fromId, meta.toId, meta.distanceKm, meta.roadName);
        if (!added.ok) return fail(context + ": " + added.message);

        everythingVerified = everythingVerified && meta.verified;
        data.info.roads.push_back(meta);
    }

    data.info.allVerified =
        everythingVerified && !data.info.locations.empty() && !data.info.roads.empty();
    return OpResult::success();
}

OpResult loadHospitals(const std::string& path, StaticData& data) {
    json root;
    OpResult status = readJsonFile(path, root);
    if (!status.ok) return status;

    const json* items = findArray(root, "hospitals");
    if (items == nullptr) return fail("hospitals.json: the 'hospitals' array is required.");

    if (root.contains("farePolicy")) {
        if (!root.at("farePolicy").is_object()) return fail("hospitals.json: 'farePolicy' must be an object.");
        const json& policy = root.at("farePolicy");
        status = readNumber(policy, "baseFarePkr", true, data.farePolicy.baseFarePkr, "hospitals.json farePolicy");
        if (!status.ok) return status;
        status = readNumber(policy, "perKmPkr", true, data.farePolicy.perKmPkr, "hospitals.json farePolicy");
        if (!status.ok) return status;
        status = readNumber(policy, "perMinutePkr", true, data.farePolicy.perMinutePkr, "hospitals.json farePolicy");
        if (!status.ok) return status;
    }

    std::size_t number = 0;
    for (const json& item : *items) {
        ++number;
        const std::string context = "hospitals.json hospital #" + std::to_string(number);
        if (!item.is_object()) return fail(context + " must be an object.");

        Hospital hospital;
        status = readString(item, "id", true, hospital.id, context);
        if (!status.ok) return status;
        status = readString(item, "name", true, hospital.name, context);
        if (!status.ok) return status;
        status = readString(item, "locationId", true, hospital.locationId, context);
        if (!status.ok) return status;
        status = readStringArray(item, "specialties", hospital.specialties, context);
        if (!status.ok) return status;
        if (hospital.specialties.empty()) hospital.specialties.push_back("General");
        data.hospitals.push_back(hospital);
    }
    return OpResult::success();
}

OpResult loadAmbulances(const std::string& path, StaticData& data) {
    json root;
    OpResult status = readJsonFile(path, root);
    if (!status.ok) return status;

    const json* items = findArray(root, "ambulances");
    if (items == nullptr) return fail("ambulances.json: the 'ambulances' array is required.");

    std::size_t number = 0;
    for (const json& item : *items) {
        ++number;
        const std::string context = "ambulances.json ambulance #" + std::to_string(number);
        if (!item.is_object()) return fail(context + " must be an object.");

        Ambulance ambulance;
        status = readString(item, "id", true, ambulance.id, context);
        if (!status.ok) return status;
        ambulance.name = ambulance.id;  // default display name
        status = readString(item, "name", false, ambulance.name, context);
        if (!status.ok) return status;
        status = readString(item, "baseLocationId", true, ambulance.baseLocationId, context);
        if (!status.ok) return status;
        data.ambulances.push_back(ambulance);
    }
    return OpResult::success();
}

}  // namespace

OpResult loadStaticData(const std::string& dataDir, StaticData& out) {
    const std::filesystem::path folder(dataDir);
    StaticData loaded;  // built on the side; `out` is only replaced on success

    OpResult status = loadMap((folder / "map.json").string(), loaded);
    if (!status.ok) return status;
    status = loadHospitals((folder / "hospitals.json").string(), loaded);
    if (!status.ok) return status;
    status = loadAmbulances((folder / "ambulances.json").string(), loaded);
    if (!status.ok) return status;

    out = std::move(loaded);
    return OpResult::success();
}

}  // namespace resq
