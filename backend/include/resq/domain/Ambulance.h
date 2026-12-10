// Ambulance.h - a simulated ambulance record (fictional IDs, simulated status).
#ifndef RESQ_DOMAIN_AMBULANCE_H
#define RESQ_DOMAIN_AMBULANCE_H

#include <string>

namespace resq {

enum class AmbulanceStatus { Available, Busy };

struct Ambulance {
    std::string id;              // e.g. "AMB-01" (read from the data file)
    std::string name;            // display name
    std::string baseLocationId;  // graph vertex where the ambulance waits
    AmbulanceStatus status = AmbulanceStatus::Available;
    std::string currentEmergencyId;  // empty unless Busy
};

std::string ambulanceStatusToString(AmbulanceStatus status);

}  // namespace resq

#endif  // RESQ_DOMAIN_AMBULANCE_H
