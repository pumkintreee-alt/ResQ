// Ambulance.cpp
#include "resq/domain/Ambulance.h"

namespace resq {

std::string ambulanceStatusToString(AmbulanceStatus status) {
    switch (status) {
        case AmbulanceStatus::Available: return "Available";
        case AmbulanceStatus::Busy:      return "Busy";
    }
    return "Unknown";
}

}  // namespace resq
