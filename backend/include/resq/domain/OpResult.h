// OpResult.h
// ---------------------------------------------------------------------------
// The outcome of an operation that can be refused: either success, or a failure
// with a machine-readable CODE and a human-readable MESSAGE.
//
// The DSA/dispatch code never knows about HTTP. The API layer later maps each
// code to an HTTP status (e.g. EMERGENCY_NOT_FOUND -> 404, AMBULANCE_BUSY -> 409).
// ---------------------------------------------------------------------------
#ifndef RESQ_DOMAIN_OP_RESULT_H
#define RESQ_DOMAIN_OP_RESULT_H

#include <string>
#include <utility>

namespace resq {

namespace errors {
// Invalid input values
inline constexpr const char* kInvalidField = "INVALID_FIELD";
inline constexpr const char* kInvalidPriority = "INVALID_PRIORITY";
inline constexpr const char* kInvalidStatus = "INVALID_STATUS";
inline constexpr const char* kInvalidDistance = "INVALID_DISTANCE";
inline constexpr const char* kInvalidRoad = "INVALID_ROAD";
inline constexpr const char* kDuplicateLocation = "DUPLICATE_LOCATION";
inline constexpr const char* kDuplicateRoad = "DUPLICATE_ROAD";
inline constexpr const char* kDuplicateId = "DUPLICATE_ID";
inline constexpr const char* kUnknownLocation = "UNKNOWN_LOCATION";
inline constexpr const char* kInvalidPickup = "INVALID_PICKUP_LOCATION";
inline constexpr const char* kInvalidTraffic = "INVALID_TRAFFIC_LEVEL";
// Referenced records that do not exist
inline constexpr const char* kEmergencyNotFound = "EMERGENCY_NOT_FOUND";
inline constexpr const char* kAmbulanceNotFound = "AMBULANCE_NOT_FOUND";
inline constexpr const char* kHospitalNotFound = "HOSPITAL_NOT_FOUND";
inline constexpr const char* kRoadNotFound = "ROAD_NOT_FOUND";
// The request is valid but conflicts with the current state
inline constexpr const char* kInvalidState = "INVALID_STATE";
inline constexpr const char* kInvalidTransition = "INVALID_TRANSITION";
inline constexpr const char* kNotNextInQueue = "NOT_NEXT_IN_QUEUE";
inline constexpr const char* kNoPendingEmergency = "NO_PENDING_EMERGENCY";
inline constexpr const char* kAmbulanceBusy = "AMBULANCE_BUSY";
inline constexpr const char* kAmbulanceUnreachable = "AMBULANCE_UNREACHABLE";
inline constexpr const char* kHospitalUnreachable = "HOSPITAL_UNREACHABLE";
inline constexpr const char* kHospitalRequired = "HOSPITAL_REQUIRED";
inline constexpr const char* kHospitalUnsuitable = "HOSPITAL_UNSUITABLE";
// Stored data is inconsistent / could not be saved
inline constexpr const char* kInconsistentData = "INCONSISTENT_DATA";
inline constexpr const char* kPersistenceFailed = "PERSISTENCE_FAILED";
}  // namespace errors

struct OpResult {
    bool ok = true;
    std::string code;     // empty when ok
    std::string message;  // empty when ok

    static OpResult success() { return OpResult(); }

    static OpResult failure(std::string errorCode, std::string errorMessage) {
        OpResult result;
        result.ok = false;
        result.code = std::move(errorCode);
        result.message = std::move(errorMessage);
        return result;
    }
};

}  // namespace resq

#endif  // RESQ_DOMAIN_OP_RESULT_H
