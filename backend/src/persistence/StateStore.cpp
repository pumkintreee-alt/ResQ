// StateStore.cpp
#include "resq/persistence/StateStore.h"

#include <limits>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "nlohmann/json.hpp"

namespace resq {

namespace {

using json = nlohmann::json;

// v1: emergencies only.  v2: + trip times/ETAs, traffic, simulation speed.
// Version 1 files are still read (the new fields get their defaults).
const int kStateSchemaVersion = 2;

json stringArray(const std::vector<std::string>& values) {
    json array = json::array();
    for (const std::string& value : values) {
        array.push_back(value);
    }
    return array;
}

json emergencyToJson(const Emergency& emergency) {
    json item = json::object();
    item["id"] = emergency.id;
    item["sequence"] = emergency.sequence;
    item["locationId"] = emergency.locationId;
    item["description"] = emergency.description;
    item["emergencyType"] = emergency.emergencyType;
    item["priority"] = priorityToString(emergency.priority);
    item["status"] = statusToString(emergency.status);
    item["assignedAmbulanceId"] = emergency.assignedAmbulanceId;
    item["ambulanceDistanceKm"] = emergency.ambulanceDistanceKm;
    item["ambulanceRoute"] = stringArray(emergency.ambulanceRoute);
    item["hospitalId"] = emergency.hospitalId;
    item["hospitalDistanceKm"] = emergency.hospitalDistanceKm;
    item["hospitalRoute"] = stringArray(emergency.hospitalRoute);
    item["createdAt"] = emergency.createdAt;
    item["dispatchedAt"] = emergency.dispatchedAt;
    item["tripStartedAt"] = emergency.tripStartedAt;
    item["completedAt"] = emergency.completedAt;
    item["ambulanceEtaMinutes"] = emergency.ambulanceEtaMinutes;
    item["hospitalEtaMinutes"] = emergency.hospitalEtaMinutes;
    item["hospitalFareBasePkr"] = emergency.hospitalFareBasePkr;
    item["hospitalFareDistancePkr"] = emergency.hospitalFareDistancePkr;
    item["hospitalFareTimePkr"] = emergency.hospitalFareTimePkr;
    item["hospitalFareTotalPkr"] = emergency.hospitalFareTotalPkr;
    item["tripStartSimMinutes"] = emergency.tripStartSimMinutes;
    item["ambulanceLegMinutes"] = emergency.ambulanceLegMinutes;
    item["hospitalLegMinutes"] = emergency.hospitalLegMinutes;
    return item;
}

bool readText(const json& object, const char* key, std::string& out) {
    if (!object.contains(key) || !object.at(key).is_string()) return false;
    out = object.at(key).get<std::string>();
    return true;
}

bool readNumber(const json& object, const char* key, double& out) {
    if (!object.contains(key) || !object.at(key).is_number()) return false;
    out = object.at(key).get<double>();
    return true;
}

// Optional fields (missing in version-1 files): a missing key keeps the default 0,
// but a key that IS present must be a number.
bool readOptionalNumber(const json& object, const char* key, double& out) {
    if (!object.contains(key)) return true;
    return readNumber(object, key, out);
}

bool readOptionalTime(const json& object, const char* key, long long& out) {
    if (!object.contains(key)) return true;
    if (!object.at(key).is_number_integer()) return false;
    out = object.at(key).get<long long>();
    return out >= 0;
}

bool readOptionalNumberArray(const json& object, const char* key, std::vector<double>& out) {
    if (!object.contains(key)) return true;
    if (!object.at(key).is_array()) return false;
    out.clear();
    for (const json& value : object.at(key)) {
        if (!value.is_number()) return false;
        out.push_back(value.get<double>());
    }
    return true;
}

bool readTextArray(const json& object, const char* key, std::vector<std::string>& out) {
    if (!object.contains(key) || !object.at(key).is_array()) return false;
    out.clear();
    for (const json& element : object.at(key)) {
        if (!element.is_string()) return false;
        out.push_back(element.get<std::string>());
    }
    return true;
}

bool emergencyFromJson(const json& item, Emergency& out) {
    if (!item.is_object()) return false;

    std::string priorityText;
    std::string statusText;
    if (!item.contains("sequence") || !item.at("sequence").is_number_integer()) return false;
    out.sequence = item.at("sequence").get<int>();

    if (!readText(item, "id", out.id) || !readText(item, "locationId", out.locationId) ||
        !readText(item, "description", out.description) ||
        !readText(item, "priority", priorityText) || !readText(item, "status", statusText) ||
        !readText(item, "assignedAmbulanceId", out.assignedAmbulanceId) ||
        !readText(item, "hospitalId", out.hospitalId) ||
        !readNumber(item, "ambulanceDistanceKm", out.ambulanceDistanceKm) ||
        !readNumber(item, "hospitalDistanceKm", out.hospitalDistanceKm) ||
        !readTextArray(item, "ambulanceRoute", out.ambulanceRoute) ||
        !readTextArray(item, "hospitalRoute", out.hospitalRoute)) {
        return false;
    }
    if (item.contains("emergencyType") && !readText(item, "emergencyType", out.emergencyType)) return false;
    if (!readOptionalNumber(item, "hospitalFareBasePkr", out.hospitalFareBasePkr) ||
        !readOptionalNumber(item, "hospitalFareDistancePkr", out.hospitalFareDistancePkr) ||
        !readOptionalNumber(item, "hospitalFareTimePkr", out.hospitalFareTimePkr) ||
        !readOptionalNumber(item, "hospitalFareTotalPkr", out.hospitalFareTotalPkr) ||
        !readOptionalTime(item, "createdAt", out.createdAt) ||
        !readOptionalTime(item, "dispatchedAt", out.dispatchedAt) ||
        !readOptionalTime(item, "tripStartedAt", out.tripStartedAt) ||
        !readOptionalTime(item, "completedAt", out.completedAt) ||
        !readOptionalNumber(item, "ambulanceEtaMinutes", out.ambulanceEtaMinutes) ||
        !readOptionalNumber(item, "hospitalEtaMinutes", out.hospitalEtaMinutes) ||
        !readOptionalNumberArray(item, "ambulanceLegMinutes", out.ambulanceLegMinutes) ||
        !readOptionalNumberArray(item, "hospitalLegMinutes", out.hospitalLegMinutes)) {
        return false;
    }
    // Missing in files saved before the journey animation: DispatchManager::importState works it out.
    out.tripStartSimMinutes = std::numeric_limits<double>::quiet_NaN();
    if (item.contains("tripStartSimMinutes") && !readNumber(item, "tripStartSimMinutes", out.tripStartSimMinutes)) {
        return false;
    }
    return priorityFromString(priorityText, out.priority) &&
           statusFromString(statusText, out.status);
}


}  // namespace

void StateStore::setPath(const std::string& path) { path_ = path; }
const std::string& StateStore::path() const { return path_; }

StateStore::LoadResult StateStore::load() const {
    LoadResult result;
    namespace fs = std::filesystem;

    std::error_code ignored;
    if (!fs::exists(fs::path(path_), ignored)) {
        result.status = LoadStatus::Missing;
        return result;
    }

    const auto corrupt = [&result](const std::string& why) {
        result.status = LoadStatus::Corrupt;
        result.message = why;
        return result;
    };

    std::ifstream file(path_, std::ios::binary);
    if (!file) return corrupt("the state file exists but cannot be opened");

    const json root = json::parse(file, nullptr, false);
    if (root.is_discarded() || !root.is_object()) return corrupt("the state file is not valid JSON");

    if (!root.contains("schemaVersion") || !root.at("schemaVersion").is_number_integer() ||
        (root.at("schemaVersion").get<int>() < 1 || root.at("schemaVersion").get<int>() > kStateSchemaVersion)) {
        return corrupt("the state file has an unsupported schema version");
    }
    if (!root.contains("nextSequence") || !root.at("nextSequence").is_number_integer()) {
        return corrupt("the state file has no valid sequence counter");
    }
    if (!root.contains("emergencies") || !root.at("emergencies").is_array()) {
        return corrupt("the state file has no emergency list");
    }

    result.snapshot.nextSequence = root.at("nextSequence").get<int>();
    for (const json& item : root.at("emergencies")) {
        Emergency emergency;
        if (!emergencyFromJson(item, emergency)) {
            return corrupt("an emergency record in the state file is malformed");
        }
        result.snapshot.emergencies.push_back(emergency);
    }

    // Optional (version 2): simulation speed and the roads whose traffic is not Clear.
    if (root.contains("timeScale")) {
        if (!root.at("timeScale").is_number()) return corrupt("the simulation speed is not a number");
        result.snapshot.timeScale = root.at("timeScale").get<double>();
    }
    if (root.contains("simMinutes")) {
        if (!root.at("simMinutes").is_number()) return corrupt("the simulation clock is not a number");
        result.snapshot.simMinutes = root.at("simMinutes").get<double>();
    }
    if (root.contains("paused")) {
        if (!root.at("paused").is_boolean()) return corrupt("the paused flag is not true/false");
        result.snapshot.paused = root.at("paused").get<bool>();
    }
    if (root.contains("savedAtMillis")) {
        if (!root.at("savedAtMillis").is_number_integer()) return corrupt("the saved-at time is not a whole number");
        result.snapshot.savedAtMillis = root.at("savedAtMillis").get<long long>();
    }
    if (root.contains("traffic")) {
        if (!root.at("traffic").is_array()) return corrupt("the traffic list is malformed");
        for (const json& item : root.at("traffic")) {
            TrafficEntry entry;
            std::string levelText;
            if (!item.is_object() || !readText(item, "from", entry.fromId) ||
                !readText(item, "to", entry.toId) || !readText(item, "level", levelText) ||
                !trafficLevelFromString(levelText, entry.level)) {
                return corrupt("a traffic entry in the state file is malformed");
            }
            result.snapshot.traffic.push_back(entry);
        }
    }
    result.status = LoadStatus::Loaded;
    return result;
}

OpResult StateStore::save(const StateSnapshot& snapshot) const {
    namespace fs = std::filesystem;

    json document = json::object();
    document["schemaVersion"] = kStateSchemaVersion;
    document["nextSequence"] = snapshot.nextSequence;
    json list = json::array();
    for (const Emergency& emergency : snapshot.emergencies) {
        list.push_back(emergencyToJson(emergency));
    }
    document["emergencies"] = list;
    document["timeScale"] = snapshot.timeScale;
    document["simMinutes"] = snapshot.simMinutes;
    document["paused"] = snapshot.paused;
    document["savedAtMillis"] = snapshot.savedAtMillis;
    json trafficList = json::array();
    for (const TrafficEntry& entry : snapshot.traffic) {
        json item = json::object();
        item["from"] = entry.fromId;
        item["to"] = entry.toId;
        item["level"] = trafficLevelToString(entry.level);
        trafficList.push_back(item);
    }
    document["traffic"] = trafficList;
    const std::string text = document.dump(2, ' ', false, json::error_handler_t::replace);

    const fs::path target(path_);
    std::error_code error;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), error);  // a failure shows up when writing
    }

    fs::path temporary = target;
    temporary += ".tmp";
    fs::path backup = target;
    backup += ".bak";

    // 1. Write the complete new content to the temporary file.
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            return OpResult::failure(errors::kPersistenceFailed, "Cannot create the temporary state file.");
        }
        out << text;
        out.flush();
        if (!out) {
            std::error_code ignored;
            fs::remove(temporary, ignored);
            return OpResult::failure(errors::kPersistenceFailed, "Cannot write the temporary state file.");
        }
    }

    // 2. Keep the previous good file as a backup (best effort).
    if (fs::exists(target, error)) {
        fs::copy_file(target, backup, fs::copy_options::overwrite_existing, error);
    }

    // 3. Replace the real file. rename() is the safe way; if the platform
    //    refuses to replace an existing file, fall back to copy-over.
    error.clear();
    fs::rename(temporary, target, error);
    if (error) {
        error.clear();
        fs::copy_file(temporary, target, fs::copy_options::overwrite_existing, error);
        std::error_code ignored;
        fs::remove(temporary, ignored);
        if (error) {
            return OpResult::failure(errors::kPersistenceFailed, "Cannot replace the state file.");
        }
    }
    return OpResult::success();
}

void StateStore::quarantineFile() const {
    namespace fs = std::filesystem;
    fs::path target(path_);
    fs::path aside = target;
    aside += ".corrupt";

    std::error_code error;
    fs::copy_file(target, aside, fs::copy_options::overwrite_existing, error);
    if (!error) {
        fs::remove(target, error);
    }
}

}  // namespace resq
