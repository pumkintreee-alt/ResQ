// Application.cpp
#include "resq/app/Application.h"

#include <unordered_set>

namespace resq {

OpResult Application::initialize(const std::string& dataDir, const std::string& statePath) {
    notices_.clear();

    // 1. Fixed data. Any problem here is fatal (we refuse to run on bad data).
    StaticData data;
    OpResult status = loadStaticData(dataDir, data);
    if (!status.ok) {
        return status;
    }

    dataset_ = data.info;
    if (!data.graph.isConnected()) {
        notices_.push_back("Warning: the road network is not fully connected. Some locations "
                           "cannot reach each other and will be reported as unreachable.");
    }
    if (!dataset_.allVerified) {
        notices_.push_back("Warning: the road data is NOT fully verified (placeholder or unchecked "
                           "values). Do not treat distances as real.");
    }

    status = manager_.initialize(std::move(data.graph), std::move(data.ambulances),
                                 std::move(data.hospitals), data.assumedSpeedKmh,
                                 kDefaultMaxDescriptionLength, data.farePolicy);
    if (!status.ok) {
        return status;
    }

    // Hospitals and ambulance bases are DESTINATIONS / STARTING POINTS, never pickup areas.
    std::unordered_set<std::string> notPickup;
    for (const LocationMeta& meta : dataset_.locations) {
        if (meta.type == "Hospital" || meta.type == "AmbulanceBase") {
            notPickup.insert(meta.id);
        }
    }
    manager_.setNonPickupLocations(std::move(notPickup));

    // 2. Saved state.
    store_.setPath(statePath);
    const StateStore::LoadResult saved = store_.load();

    if (saved.status == StateStore::LoadStatus::Missing) {
        notices_.push_back("No saved state found: starting with an empty simulation.");
    } else if (saved.status == StateStore::LoadStatus::Corrupt) {
        store_.quarantineFile();
        notices_.push_back("The saved state could not be used (" + saved.message +
                           "). It was moved to '" + statePath + ".corrupt'; starting empty.");
    } else {
        const OpResult imported = manager_.importState(saved.snapshot);
        if (imported.ok) {
            notices_.push_back("Restored " + std::to_string(saved.snapshot.emergencies.size()) +
                               " emergency record(s) from the saved state.");
        } else {
            // importState changes nothing when it refuses, so we are still empty.
            store_.quarantineFile();
            notices_.push_back("The saved state was inconsistent (" + imported.message +
                               "). It was moved to '" + statePath + ".corrupt'; starting empty.");
        }
    }
    return OpResult::success();
}

}  // namespace resq
