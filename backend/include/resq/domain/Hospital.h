// Hospital.h - a destination record. Only name and location: the project makes
// NO claim about bed availability or clinical suitability.
#ifndef RESQ_DOMAIN_HOSPITAL_H
#define RESQ_DOMAIN_HOSPITAL_H

#include <string>

namespace resq {

struct Hospital {
    std::string id;           // read from the data file
    std::string name;
    std::string locationId;   // graph vertex of the hospital
};

}  // namespace resq

#endif  // RESQ_DOMAIN_HOSPITAL_H
