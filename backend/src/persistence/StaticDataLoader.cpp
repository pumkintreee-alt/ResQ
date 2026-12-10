// StaticDataLoader.cpp
#include "resq/persistence/StaticDataLoader.h"

#include <cmath>
#include <filesystem>
#include <fstream>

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

    // --- roads ---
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
