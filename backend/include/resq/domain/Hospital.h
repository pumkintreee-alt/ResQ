// Hospital.h - a destination record. Only name and location: the project makes
// NO claim about bed availability or clinical suitability.
#ifndef RESQ_DOMAIN_HOSPITAL_H
#define RESQ_DOMAIN_HOSPITAL_H

#include <string>
#include <vector>

namespace resq {

struct FarePolicy {
    double baseFarePkr = 200.0;
    double perKmPkr = 50.0;
    double perMinutePkr = 10.0;
};

struct Hospital {
    std::string id;           // read from the data file
    std::string name;
    std::string locationId;   // graph vertex of the hospital
    std::vector<std::string> specialties = {"General"}; // explicitly supported emergency categories
};

}  // namespace resq

#endif  // RESQ_DOMAIN_HOSPITAL_H
