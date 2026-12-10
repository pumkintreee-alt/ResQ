// StateStore.h
// ---------------------------------------------------------------------------
// Saves and loads the CHANGING data (emergencies + the sequence counter) in
// one JSON file, so nothing is lost when the application restarts.
//
// SAFE SAVING: the new content is first written to "<file>.tmp"; the previous
// good file is copied to "<file>.bak"; only then is the temp file renamed over
// the real file. A crash in the middle therefore never leaves a half-written
// state file.
// ---------------------------------------------------------------------------
#ifndef RESQ_PERSISTENCE_STATE_STORE_H
#define RESQ_PERSISTENCE_STATE_STORE_H

#include <string>

#include "resq/domain/OpResult.h"
#include "resq/services/DispatchManager.h"

namespace resq {

class StateStore {
public:
    enum class LoadStatus {
        Missing,  // no state file yet (normal on first start)
        Loaded,   // read and well-formed
        Corrupt   // exists but unreadable / not valid / wrong structure
    };

    struct LoadResult {
        LoadStatus status = LoadStatus::Missing;
        StateSnapshot snapshot;
        std::string message;  // explains Corrupt
    };

    void setPath(const std::string& path);
    const std::string& path() const;

    LoadResult load() const;
    OpResult save(const StateSnapshot& snapshot) const;

    // Moves an unusable state file aside ("<file>.corrupt") so that it is not
    // overwritten and can be inspected. Failures are ignored.
    void quarantineFile() const;

private:
    std::string path_;
};

}  // namespace resq

#endif  // RESQ_PERSISTENCE_STATE_STORE_H
