// Emergency.cpp
#include "resq/domain/Emergency.h"

#include <cctype>
#include <iomanip>
#include <sstream>

namespace resq {

namespace {

// One table is the single source of truth for priority names, so
// priorityToString and priorityFromString can never disagree.
struct PriorityName {
    Priority priority;
    const char* name;
};

const PriorityName kPriorityNames[] = {
    {Priority::Low, "Low"},
    {Priority::Medium, "Medium"},
    {Priority::High, "High"}
};

struct StatusName {
    EmergencyStatus status;
    const char* key;  // lower case, without spaces/underscores/hyphens
};

const StatusName kStatusNames[] = {
    {EmergencyStatus::Pending, "pending"},
    {EmergencyStatus::Assigned, "assigned"},
    {EmergencyStatus::EnRoute, "enroute"},
    {EmergencyStatus::Completed, "completed"}
};

std::string toLowerCase(const std::string& text) {
    std::string lower = text;
    for (char& letter : lower) {
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    }
    return lower;
}

}  // namespace

bool comesBefore(const Emergency& a, const Emergency& b) {
    // Rule 1: a higher priority is served first.
    if (a.priority != b.priority) {
        return static_cast<int>(a.priority) > static_cast<int>(b.priority);
    }
    // Rule 2: same priority -> the earlier arrival (smaller sequence) first.
    // We compare sequence numbers, not clock times, because two requests can
    // arrive within the same second but never get the same sequence number.
    return a.sequence < b.sequence;
}

std::string priorityToString(Priority priority) {
    for (const PriorityName& entry : kPriorityNames) {
        if (entry.priority == priority) {
            return entry.name;
        }
    }
    return "Unknown";
}

bool isValidPriority(Priority priority) {
    // Uses the same table as the text conversions: one source of truth.
    for (const PriorityName& entry : kPriorityNames) {
        if (entry.priority == priority) {
            return true;
        }
    }
    return false;
}

bool priorityFromString(const std::string& text, Priority& result) {
    const std::string wanted = toLowerCase(text);
    for (const PriorityName& entry : kPriorityNames) {
        if (toLowerCase(entry.name) == wanted) {
            result = entry.priority;
            return true;
        }
    }
    return false;
}

std::string statusToString(EmergencyStatus status) {
    switch (status) {
        case EmergencyStatus::Pending:   return "Pending";
        case EmergencyStatus::Assigned:  return "Assigned";
        case EmergencyStatus::EnRoute:   return "En Route";
        case EmergencyStatus::Completed: return "Completed";
    }
    return "Unknown";
}

bool statusFromString(const std::string& text, EmergencyStatus& result) {
    std::string key;
    for (char letter : text) {
        if (letter == ' ' || letter == '_' || letter == '-') {
            continue;
        }
        key += static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    }
    for (const StatusName& entry : kStatusNames) {
        if (key == entry.key) {
            result = entry.status;
            return true;
        }
    }
    return false;
}

std::string makeEmergencyId(int sequence) {
    // Sequence numbers below the first issued number are not real arrivals.
    if (sequence < kFirstSequenceNumber) {
        return "";
    }
    std::ostringstream stream;
    stream << kEmergencyIdPrefix << std::setw(kEmergencyIdDigits)
           << std::setfill('0') << sequence;
    return stream.str();
}

}  // namespace resq
