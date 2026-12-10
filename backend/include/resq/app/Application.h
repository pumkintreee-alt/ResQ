// Application.h
// ---------------------------------------------------------------------------
// Start-up wiring shared by main() and the integration tests:
//   1. load the fixed data files (graph, ambulances, hospitals),
//   2. build the DispatchManager,
//   3. restore the saved emergencies (if any) so no data is lost on restart.
//
// Start-up rules:
//   - missing/invalid FIXED data      -> initialize() fails with a clear message
//   - no saved state yet              -> start empty (normal first run)
//   - unreadable / inconsistent state -> the file is moved aside ("*.corrupt")
//                                        and the server starts empty, with a notice
// ---------------------------------------------------------------------------
#ifndef RESQ_APP_APPLICATION_H
#define RESQ_APP_APPLICATION_H

#include <string>
#include <vector>

#include "resq/domain/OpResult.h"
#include "resq/persistence/StateStore.h"
#include "resq/persistence/StaticDataLoader.h"
#include "resq/services/DispatchManager.h"

namespace resq {

class Application {
public:
    OpResult initialize(const std::string& dataDir, const std::string& statePath);

    DispatchManager& manager() { return manager_; }
    const DispatchManager& manager() const { return manager_; }
    const DatasetInfo& dataset() const { return dataset_; }
    StateStore& store() { return store_; }

    // Human-readable messages about what happened during start-up.
    const std::vector<std::string>& startupNotices() const { return notices_; }

private:
    DispatchManager manager_;
    DatasetInfo dataset_;
    StateStore store_;
    std::vector<std::string> notices_;
};

}  // namespace resq

#endif  // RESQ_APP_APPLICATION_H
