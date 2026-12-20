// ApiServer.cpp
#include "resq/api/ApiServer.h"

#include <cmath>
#include <exception>
#include <iostream>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"

namespace resq {

namespace {

using json = nlohmann::json;

// Longest accepted identifier (emergency, ambulance, hospital or location id).
const std::size_t kMaxIdLength = 64;

const char* const kSimulationNotice =
    "Educational simulation only. Not a real emergency service. Priorities are demonstration "
    "labels, not medical triage.";
const char* const kEstimateNote =
    "Estimated road distance and travel time from the emergency pickup to the hospital. "
    "Fare is an illustrative simulation estimate, not a real ambulance charge.";
const char* const kTrafficNotice =
    "Traffic levels are SIMULATED. They are chosen on this screen and are not live traffic data.";

// ---------------------------------------------------------------------------
// Response helpers
// ---------------------------------------------------------------------------

std::string dumpJson(const json& value) {
    // 'replace' swaps invalid UTF-8 for a placeholder instead of throwing.
    return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

void sendJson(httplib::Response& response, int status, const json& body) {
    response.status = status;
    response.set_content(dumpJson(body), "application/json");
}

void sendError(httplib::Response& response, int status, const std::string& code,
               const std::string& message) {
    json error = json::object();
    error["code"] = code;
    error["message"] = message;
    json body = json::object();
    body["error"] = error;
    sendJson(response, status, body);
}

// Which HTTP status belongs to which error code from the dispatch code.
int httpStatusFor(const std::string& code) {
    if (code == errors::kEmergencyNotFound || code == errors::kAmbulanceNotFound ||
        code == errors::kHospitalNotFound || code == errors::kRoadNotFound) {
        return 404;  // a referenced record does not exist
    }
    if (code == errors::kInvalidState || code == errors::kInvalidTransition ||
        code == errors::kNotNextInQueue || code == errors::kNoPendingEmergency ||
        code == errors::kAmbulanceBusy || code == errors::kAmbulanceUnreachable ||
        code == errors::kHospitalUnreachable || code == errors::kHospitalRequired ||
        code == errors::kHospitalUnsuitable) {
        return 409;  // valid request, but it conflicts with the current state
    }
    if (code == errors::kInconsistentData || code == errors::kPersistenceFailed) {
        return 500;
    }
    return 400;  // invalid input value (unknown location, bad priority, ...)
}

void sendOpError(httplib::Response& response, const OpResult& result) {
    const int status = httpStatusFor(result.code);
    if (status == 500) {
        // Internal details go to the server console, never to the client.
        std::cerr << "[error] " << result.code << ": " << result.message << "\n";
        sendError(response, 500, "INTERNAL_ERROR", "An internal error occurred.");
        return;
    }
    sendError(response, status, result.code, result.message);
}

// ---------------------------------------------------------------------------
// Request helpers
// ---------------------------------------------------------------------------

bool isBlank(const std::string& text) {
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

// Parses the request body. Rejects empty bodies (unless allowed), malformed
// JSON and JSON that is not an object.
bool parseJsonBody(const httplib::Request& request, httplib::Response& response, json& body,
                   bool allowEmpty) {
    if (isBlank(request.body)) {
        if (allowEmpty) {
            body = json::object();
            return true;
        }
        sendError(response, 400, "MALFORMED_JSON", "The request body is empty. Send a JSON object.");
        return false;
    }
    body = json::parse(request.body, nullptr, false);  // false: do not throw
    if (body.is_discarded()) {
        sendError(response, 400, "MALFORMED_JSON", "The request body is not valid JSON.");
        return false;
    }
    if (!body.is_object()) {
        sendError(response, 400, "MALFORMED_JSON", "The request body must be a JSON object.");
        return false;
    }
    return true;
}

bool readRequiredString(const json& body, const char* field, httplib::Response& response,
                        std::string& out) {
    if (!body.contains(field) || !body.at(field).is_string()) {
        sendError(response, 400, errors::kInvalidField,
                  std::string("Field '") + field + "' is required and must be text.");
        return false;
    }
    out = body.at(field).get<std::string>();
    return true;
}

// An identifier: text, not empty, at most kMaxIdLength characters.
bool readIdField(const json& body, const char* field, httplib::Response& response,
                 std::string& out) {
    if (!readRequiredString(body, field, response, out)) {
        return false;
    }
    if (out.empty() || out.size() > kMaxIdLength) {
        sendError(response, 400, errors::kInvalidField,
                  std::string("Field '") + field + "' must be 1 to " +
                      std::to_string(kMaxIdLength) + " characters.");
        return false;
    }
    return true;
}

bool checkQueryLength(const std::string& value, const char* name, httplib::Response& response) {
    if (value.empty() || value.size() > kMaxIdLength) {
        sendError(response, 400, errors::kInvalidField,
                  std::string("Query parameter '") + name + "' must be 1 to " +
                      std::to_string(kMaxIdLength) + " characters.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// JSON building (display rounding only; the calculations stay in C++ core)
// ---------------------------------------------------------------------------

double roundKm(double km) { return std::round(km * 1000.0) / 1000.0; }          // to metres
double roundMinutes(double minutes) { return std::round(minutes * 10.0) / 10.0; }

json nullableText(const std::string& text) {
    if (text.empty()) {
        return json(nullptr);
    }
    return json(text);
}

json locationRef(const Graph& graph, const std::string& locationId) {
    json item = json::object();
    item["id"] = locationId;
    const int index = graph.indexOf(locationId);
    item["name"] = index >= 0 ? graph.nameOf(index) : std::string();
    if (index >= 0 && graph.hasCoordinates(index)) {
        const GeoPoint& point = graph.coordinatesOf(index);
        item["latitude"] = point.latitude;
        item["longitude"] = point.longitude;
    } else {
        item["latitude"] = nullptr;
        item["longitude"] = nullptr;
    }
    return item;
}

json routeLocations(const Graph& graph, const std::vector<std::string>& ids) {
    json list = json::array();
    for (const std::string& id : ids) {
        list.push_back(locationRef(graph, id));
    }
    return list;
}

// `etaMinutes` > 0 is the traffic-adjusted ETA stored when the leg was planned;
// 0 (old saved data) falls back to distance / assumed speed.
json routeObject(const DispatchManager& manager, double distanceKm,
                 const std::vector<std::string>& ids, double etaMinutes = 0.0) {
    json route = json::object();
    route["distanceKm"] = roundKm(distanceKm);
    route["estimatedMinutes"] = roundMinutes(etaMinutes > 0.0
        ? etaMinutes : distanceKm / manager.assumedSpeedKmh() * 60.0);
    route["locations"] = routeLocations(manager.graph(), ids);
    return route;
}

json segmentsToJson(const DispatchManager& manager, const std::vector<RouteSegment>& segments) {
    json list = json::array();
    for (const RouteSegment& segment : segments) {
        json item = json::object();
        item["roadId"] = segment.edgeId;
        item["from"] = locationRef(manager.graph(), segment.fromLocationId);
        item["to"] = locationRef(manager.graph(), segment.toLocationId);
        item["roadName"] = segment.roadName;
        item["distanceKm"] = roundKm(segment.distanceKm);
        if (segment.edgeId >= 0 && static_cast<std::size_t>(segment.edgeId) < manager.graph().roadCount()) {
            item["highway"] = manager.graph().edgeHighway(segment.edgeId);
            item["maxSpeedKmh"] = manager.graph().edgeMaxSpeedKmh(segment.edgeId) > 0.0
                ? json(manager.graph().edgeMaxSpeedKmh(segment.edgeId)) : json(nullptr);
        }
        item["traffic"] = trafficLevelToString(segment.traffic);
        list.push_back(item);
    }
    return list;
}

json costOrNull(double cost) {
    return std::isfinite(cost) ? json(std::round(cost * 1000.0) / 1000.0) : json(nullptr);
}

// The REAL Dijkstra trace recorded by the C++ algorithm, event by event.
json traceToJson(const DispatchManager& manager, const DijkstraTrace& trace) {
    const Graph& graph = manager.graph();
    const auto idOrNull = [&graph](int index) {
        return index >= 0 && static_cast<std::size_t>(index) < graph.vertexCount()
            ? json(graph.idOf(index)) : json(nullptr);
    };
    json out = json::object();
    out["source"] = idOrNull(trace.source);
    out["target"] = idOrNull(trace.target);
    json events = json::array();
    int step = 0;
    for (const TraceEvent& event : trace.events) {
        json item = json::object();
        item["step"] = step++;
        item["type"] = traceEventTypeToString(event.type);
        item["vertex"] = idOrNull(event.vertex);
        item["neighbour"] = idOrNull(event.neighbour);
        const auto pointOrNull = [&graph](int index) -> json {
            if (index < 0 || static_cast<std::size_t>(index) >= graph.vertexCount() || !graph.hasCoordinates(index)) return nullptr;
            const GeoPoint& point = graph.coordinatesOf(index);
            return json{{"latitude", point.latitude}, {"longitude", point.longitude}};
        };
        item["vertexPoint"] = pointOrNull(event.vertex);
        item["neighbourPoint"] = pointOrNull(event.neighbour);
        item["roadId"] = event.edgeId >= 0 ? json(event.edgeId) : json(nullptr);
        item["roadName"] = event.edgeId >= 0 && static_cast<std::size_t>(event.edgeId) < graph.roadCount()
            ? json(graph.edgeRoadName(event.edgeId)) : json(nullptr);
        const bool isEdgeEvent = event.type == TraceEventType::Examine || event.type == TraceEventType::Relax ||
                                 event.type == TraceEventType::Reject;
        item["costBefore"] = isEdgeEvent ? costOrNull(event.costBefore) : json(nullptr);
        const bool hasCost = isEdgeEvent || event.type == TraceEventType::Start ||
                             event.type == TraceEventType::Visit || event.type == TraceEventType::Finish;
        item["costAfter"] = hasCost ? costOrNull(event.costAfter) : json(nullptr);
        item["costAfterMinutes"] = hasCost
            ? json(roundMinutes(event.costAfter / manager.assumedSpeedKmh() * 60.0)) : json(nullptr);
        events.push_back(item);
    }
    out["events"] = events;
    out["eventCount"] = trace.events.size();
    return out;
}

json tripToJson(const DispatchManager& manager, const Emergency& emergency) {
    if (emergency.status == EmergencyStatus::Pending) {
        return json(nullptr);
    }
    const TripProgress progress = manager.tripProgress(emergency);
    json trip = json::object();
    trip["phase"] = progress.phase;
    trip["percent"] = std::round(progress.percent * 10.0) / 10.0;
    trip["elapsedMinutes"] = roundMinutes(progress.elapsedMinutes);
    trip["totalMinutes"] = roundMinutes(progress.totalMinutes);
    trip["remainingMinutes"] = roundMinutes(progress.remainingMinutes);
    trip["timeScale"] = manager.timeScale();
    trip["paused"] = progress.paused;
    trip["pickupMinutes"] = kPickupDwellMinutes;
    // Where the ambulance is right now: on one road of one of the two routes (or at a node).
    const TripPosition& at = progress.position;
    json position = json::object();
    position["leg"] = at.leg.empty() ? json(nullptr) : json(at.leg);
    position["segmentIndex"] = at.segmentIndex;
    position["from"] = at.fromLocationId.empty() ? json(nullptr) : locationRef(manager.graph(), at.fromLocationId);
    position["to"] = at.toLocationId.empty() ? json(nullptr) : locationRef(manager.graph(), at.toLocationId);
    position["fraction"] = std::round(at.fraction * 1000.0) / 1000.0;
    position["atLocation"] = at.atLocationId.empty() ? json(nullptr) : locationRef(manager.graph(), at.atLocationId);
    trip["position"] = position;
    return trip;
}

std::unordered_map<std::string, int> queuePositions(const DispatchManager& manager) {
    std::unordered_map<std::string, int> positions;
    int position = 1;
    for (const Emergency& waiting : manager.waitingQueue()) {
        positions[waiting.id] = position++;
    }
    return positions;
}

json emergencyToJson(const DispatchManager& manager, const Emergency& emergency,
                     const std::unordered_map<std::string, int>& positions) {
    json item = json::object();
    item["id"] = emergency.id;
    item["sequence"] = emergency.sequence;
    item["locationId"] = emergency.locationId;
    item["locationName"] = locationRef(manager.graph(), emergency.locationId).at("name");
    item["description"] = emergency.description;
    item["emergencyType"] = emergency.emergencyType;
    item["priority"] = priorityToString(emergency.priority);
    item["status"] = statusToString(emergency.status);

    const auto position = positions.find(emergency.id);
    item["queuePosition"] = position == positions.end() ? json(nullptr) : json(position->second);

    item["assignedAmbulanceId"] = nullableText(emergency.assignedAmbulanceId);
    item["ambulanceRoute"] = emergency.assignedAmbulanceId.empty()
        ? json(nullptr)
        : routeObject(manager, emergency.ambulanceDistanceKm, emergency.ambulanceRoute,
                      emergency.ambulanceEtaMinutes);

    item["hospitalId"] = nullableText(emergency.hospitalId);
    const Hospital* hospital = manager.findHospital(emergency.hospitalId);
    item["hospitalName"] = hospital == nullptr ? json(nullptr) : json(hospital->name);
    item["hospitalRoute"] = emergency.hospitalId.empty()
        ? json(nullptr)
        : routeObject(manager, emergency.hospitalDistanceKm, emergency.hospitalRoute,
                      emergency.hospitalEtaMinutes);
    item["hospitalFare"] = emergency.hospitalId.empty() ? json(nullptr) : json({
        {"currency", "PKR"}, {"baseFare", emergency.hospitalFareBasePkr},
        {"distanceCharge", emergency.hospitalFareDistancePkr},
        {"timeCharge", emergency.hospitalFareTimePkr}, {"total", emergency.hospitalFareTotalPkr},
        {"estimated", true}
    });
    item["createdAt"] = emergency.createdAt;
    item["dispatchedAt"] = emergency.dispatchedAt > 0 ? json(emergency.dispatchedAt) : json(nullptr);
    item["tripStartedAt"] = emergency.tripStartedAt > 0 ? json(emergency.tripStartedAt) : json(nullptr);
    item["completedAt"] = emergency.completedAt > 0 ? json(emergency.completedAt) : json(nullptr);
    item["trip"] = tripToJson(manager, emergency);
    return item;
}

json ambulanceToJson(const DispatchManager& manager, const Ambulance& ambulance) {
    json item = json::object();
    item["id"] = ambulance.id;
    item["name"] = ambulance.name;
    item["baseLocationId"] = ambulance.baseLocationId;
    item["baseLocationName"] = locationRef(manager.graph(), ambulance.baseLocationId).at("name");
    item["status"] = ambulanceStatusToString(ambulance.status);
    item["currentEmergencyId"] = nullableText(ambulance.currentEmergencyId);
    return item;
}

json candidateToJson(const DispatchManager& manager, const AmbulanceCandidate& candidate) {
    json item = json::object();
    item["ambulanceId"] = candidate.ambulanceId;
    item["baseLocationId"] = candidate.baseLocationId;
    item["baseLocationName"] = locationRef(manager.graph(), candidate.baseLocationId).at("name");
    item["distanceKm"] = roundKm(candidate.distanceKm);
    item["estimatedMinutes"] = roundMinutes(candidate.estimatedMinutes);   // traffic-adjusted
    item["freeFlowMinutes"] = roundMinutes(candidate.freeFlowMinutes);     // same route, no traffic
    item["trafficCostKm"] = roundKm(candidate.trafficCostKm);
    item["shortestDistanceKm"] = roundKm(candidate.shortestDistanceKm);
    item["worstTraffic"] = trafficLevelToString(candidate.worstTraffic);
    item["route"] = routeLocations(manager.graph(), candidate.routeLocationIds);
    item["segments"] = segmentsToJson(manager, candidate.segments);
    return item;
}

}  // namespace

// ===========================================================================
// Server set-up
// ===========================================================================

ApiServer::ApiServer(Application& application, ServerConfig config)
    : app_(application), config_(std::move(config)) {
    registerRoutes();
}

bool ApiServer::bind() {
    if (config_.port == 0) {
        boundPort_ = server_.bind_to_any_port(config_.host);
        return boundPort_ > 0;
    }
    boundPort_ = config_.port;
    return server_.bind_to_port(config_.host, config_.port);
}

void ApiServer::serve() { server_.listen_after_bind(); }
void ApiServer::stop() { server_.stop(); }
int ApiServer::port() const { return boundPort_; }

void ApiServer::registerRoutes() {
    if (config_.maxBodyBytes > 0) {
        server_.set_payload_max_length(config_.maxBodyBytes);  // bigger bodies get HTTP 413
    }
    server_.set_default_headers({{"Cache-Control", "no-store"}, {"X-Content-Type-Options", "nosniff"}});

    // Unknown paths / methods: answer in JSON for the API, but never overwrite a
    // response that one of our handlers already filled in.
    server_.set_error_handler([](const httplib::Request& request, httplib::Response& response) {
        if (!response.body.empty() || request.path.rfind("/api/", 0) != 0) {
            return;
        }
        if (response.status == 413) {
            sendError(response, 413, "PAYLOAD_TOO_LARGE", "The request body is too large.");
        } else if (response.status == 404) {
            sendError(response, 404, "NOT_FOUND", "This endpoint does not exist.");
        } else {
            sendError(response, response.status, "REQUEST_ERROR", "The request could not be processed.");
        }
    });

    // Anything unexpected becomes a generic 500; the details stay on the console.
    server_.set_exception_handler(
        [](const httplib::Request&, httplib::Response& response, std::exception_ptr problem) {
            try {
                if (problem) {
                    std::rethrow_exception(problem);
                }
            } catch (const std::exception& error) {
                std::cerr << "[error] unhandled exception: " << error.what() << "\n";
            } catch (...) {
                std::cerr << "[error] unhandled unknown exception\n";
            }
            sendError(response, 500, "INTERNAL_ERROR", "An internal error occurred.");
        });

    // SIMULATED TRIPS finish by themselves: before every API request, complete the trips
    // whose simulated travel time has elapsed (and save the change).
    server_.set_pre_routing_handler([this](const httplib::Request& request, httplib::Response&) {
        if (request.path.rfind("/api/", 0) == 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (app_.manager().advanceTrips() > 0) {
                const OpResult saved = app_.store().save(app_.manager().exportState());
                if (!saved.ok) {
                    std::cerr << "[error] could not save state: " << saved.message << "\n";
                }
            }
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });

    // One log line per request: method, path, status. Bodies are never logged.
    server_.set_logger([](const httplib::Request& request, const httplib::Response& response) {
        std::cout << request.method << " " << request.path << " -> " << response.status << "\n";
    });

    // Static frontend files (GET requests for existing files are served first).
    if (!config_.frontendDir.empty() && !server_.set_mount_point("/", config_.frontendDir)) {
        std::cerr << "Warning: frontend folder '" << config_.frontendDir
                  << "' not found; only the API will be served.\n";
    }

    // --- API routes. Routes are tried in the order they are registered, so
    //     "/api/emergencies/next" must come BEFORE the "/api/emergencies/{id}" pattern.
    const std::string idPattern = "([A-Za-z0-9_-]{1,64})";

    server_.Get("/api/health", [this](const httplib::Request& q, httplib::Response& r) { handleHealth(q, r); });
    server_.Get("/api/dashboard", [this](const httplib::Request& q, httplib::Response& r) { handleDashboard(q, r); });
    server_.Get("/api/map", [this](const httplib::Request& q, httplib::Response& r) { handleMap(q, r); });
    server_.Get("/api/ambulances", [this](const httplib::Request& q, httplib::Response& r) { handleAmbulances(q, r); });
    server_.Get("/api/hospitals", [this](const httplib::Request& q, httplib::Response& r) { handleHospitals(q, r); });
    server_.Get("/api/emergencies", [this](const httplib::Request& q, httplib::Response& r) { handleListEmergencies(q, r); });
    server_.Post("/api/emergencies", [this](const httplib::Request& q, httplib::Response& r) { handleCreateEmergency(q, r); });
    server_.Get("/api/emergencies/next", [this](const httplib::Request& q, httplib::Response& r) { handleNextEmergency(q, r); });
    server_.Get("/api/emergencies/" + idPattern, [this](const httplib::Request& q, httplib::Response& r) { handleGetEmergency(q, r); });
    server_.Put("/api/emergencies/" + idPattern + "/hospital", [this](const httplib::Request& q, httplib::Response& r) { handleSelectHospital(q, r); });
    server_.Patch("/api/emergencies/" + idPattern + "/status", [this](const httplib::Request& q, httplib::Response& r) { handleUpdateStatus(q, r); });
    server_.Post("/api/dispatch/recommend", [this](const httplib::Request& q, httplib::Response& r) { handleRecommend(q, r); });
    server_.Post("/api/dispatch/confirm", [this](const httplib::Request& q, httplib::Response& r) { handleConfirm(q, r); });
    server_.Get("/api/routes", [this](const httplib::Request& q, httplib::Response& r) { handleRoutes(q, r); });
    server_.Get("/api/traffic", [this](const httplib::Request& q, httplib::Response& r) { handleGetTraffic(q, r); });
    server_.Put("/api/traffic", [this](const httplib::Request& q, httplib::Response& r) { handleSetTraffic(q, r); });
    server_.Post("/api/traffic/preset", [this](const httplib::Request& q, httplib::Response& r) { handleTrafficPreset(q, r); });
    server_.Post("/api/traffic/reset", [this](const httplib::Request& q, httplib::Response& r) { handleTrafficReset(q, r); });
    server_.Get("/api/dijkstra/trace", [this](const httplib::Request& q, httplib::Response& r) { handleTrace(q, r); });
    server_.Get("/api/simulation", [this](const httplib::Request& q, httplib::Response& r) { handleSimulation(q, r); });
    server_.Post("/api/simulation/pause", [this](const httplib::Request& q, httplib::Response& r) { handlePause(q, r, true); });
    server_.Post("/api/simulation/resume", [this](const httplib::Request& q, httplib::Response& r) { handlePause(q, r, false); });
    server_.Get("/api/settings", [this](const httplib::Request& q, httplib::Response& r) { handleGetSettings(q, r); });
    server_.Put("/api/settings", [this](const httplib::Request& q, httplib::Response& r) { handleSetSettings(q, r); });
    server_.Post("/api/admin/reset", [this](const httplib::Request& q, httplib::Response& r) { handleReset(q, r); });
}

bool ApiServer::persistOrFail(httplib::Response& response) {
    const OpResult saved = app_.store().save(app_.manager().exportState());
    if (saved.ok) {
        return true;
    }
    std::cerr << "[error] could not save state: " << saved.message << "\n";
    sendError(response, 500, errors::kPersistenceFailed,
              "The change was applied but could not be saved to disk. See the server console.");
    return false;
}

// ===========================================================================
// Read-only endpoints
// ===========================================================================

void ApiServer::handleHealth(const httplib::Request&, httplib::Response& response) {
    json body = json::object();
    body["status"] = "ok";
    body["simulation"] = true;
    sendJson(response, 200, body);
}

// GET /api/dashboard -> DispatchManager::stats(), nextEmergency()  (heap peek)
void ApiServer::handleDashboard(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    const DashboardStats stats = manager.stats();

    json counts = json::object();
    counts["pending"] = stats.pending;
    counts["assigned"] = stats.assigned;
    counts["enRoute"] = stats.enRoute;
    counts["completed"] = stats.completed;
    counts["totalEmergencies"] = stats.totalEmergencies;
    counts["ambulancesAvailable"] = stats.ambulancesAvailable;
    counts["ambulancesBusy"] = stats.ambulancesBusy;
    counts["hospitals"] = stats.hospitals;
    counts["locations"] = stats.locations;
    counts["roads"] = stats.roads;
    counts["roadsModerate"] = stats.roadsModerate;
    counts["roadsHeavy"] = stats.roadsHeavy;
    counts["roadsBlocked"] = stats.roadsBlocked;
    counts["activeTrips"] = stats.assigned + stats.enRoute;

    json limits = json::object();
    limits["descriptionMaxLength"] = manager.maxDescriptionLength();

    json dataStatus = json::object();
    dataStatus["allVerified"] = app_.dataset().allVerified;
    dataStatus["note"] = app_.dataset().dataNote;

    const std::optional<Emergency> next = manager.nextEmergency();
    const std::unordered_map<std::string, int> positions = queuePositions(manager);

    json body = json::object();
    body["simulation"] = true;
    body["notice"] = kSimulationNotice;
    body["assumedAverageSpeedKmh"] = manager.assumedSpeedKmh();
    body["timeScale"] = manager.timeScale();
    body["paused"] = manager.paused();
    body["trafficNotice"] = kTrafficNotice;
    body["limits"] = limits;
    body["dataStatus"] = dataStatus;
    body["counts"] = counts;
    body["nextEmergency"] = next.has_value() ? emergencyToJson(manager, *next, positions) : json(nullptr);
    sendJson(response, 200, body);
}

// GET /api/map -> the road network, for drawing (no routing here)
void ApiServer::handleMap(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DatasetInfo& dataset = app_.dataset();
    const Graph& graph = app_.manager().graph();

    json locations = json::array();
    for (const LocationMeta& meta : dataset.locations) {
        json item = json::object();
        item["id"] = meta.id;
        item["name"] = meta.name;
        item["type"] = meta.type;
        item["latitude"] = meta.latitude.has_value() ? json(*meta.latitude) : json(nullptr);
        item["longitude"] = meta.longitude.has_value() ? json(*meta.longitude) : json(nullptr);
        item["verified"] = meta.verified;
        item["roadLatitude"] = meta.roadLatitude.has_value() ? json(*meta.roadLatitude) : json(nullptr);
        item["roadLongitude"] = meta.roadLongitude.has_value() ? json(*meta.roadLongitude) : json(nullptr);
        item["snapDistanceMeters"] = meta.snapDistanceMeters.has_value() ? json(*meta.snapDistanceMeters) : json(nullptr);
        item["matchedRoadName"] = meta.matchedRoadName;
        item["matchedRoadClass"] = meta.matchedRoadClass;
        locations.push_back(item);
    }
    json roads = json::array();
    for (const RoadMeta& meta : dataset.roads) {
        json item = json::object();
        item["from"] = meta.fromId;
        item["to"] = meta.toId;
        item["distanceKm"] = meta.distanceKm;
        item["roadName"] = meta.roadName;
        item["source"] = nullableText(meta.source);
        item["dateChecked"] = nullableText(meta.dateChecked);
        item["verified"] = meta.verified;
        roads.push_back(item);
    }

    json body = json::object();
    body["allVerified"] = dataset.allVerified;
    body["dataNote"] = dataset.dataNote;
    body["roadNetworkSource"] = dataset.roadNetworkSource;
    body["roadNetworkAttribution"] = dataset.roadNetworkAttribution;
    body["roadNetworkLicense"] = dataset.roadNetworkLicense;
    body["roadNetworkJunctions"] = dataset.roadNetworkJunctions;
    body["locations"] = locations;
    body["roads"] = roads;

    // Compact, coordinate-backed vector geometry for the embedded ResQ map.
    // Every edge index is the same physical edge id used by C++ Dijkstra traces.
    // This keeps route exploration, the selected path and the basemap on one graph.
    json geometry = json::object();
    json points = json::array();
    points.get_ref<json::array_t&>().reserve(graph.vertexCount());
    for (std::size_t vertex = 0; vertex < graph.vertexCount(); ++vertex) {
        if (!graph.hasCoordinates(static_cast<int>(vertex))) {
            points.push_back(nullptr);
            continue;
        }
        const GeoPoint& point = graph.coordinatesOf(static_cast<int>(vertex));
        points.push_back(json::array({point.latitude, point.longitude}));
    }

    std::unordered_map<std::string, int> roadNameIndex;
    std::unordered_map<std::string, int> highwayIndex;
    std::unordered_map<std::string, int> wayIndex;
    std::vector<std::string> roadNames;
    std::vector<std::string> highwayNames;
    std::vector<std::string> wayIds;
    json edges = json::array();
    edges.get_ref<json::array_t&>().reserve(graph.roadCount());
    for (std::size_t edge = 0; edge < graph.roadCount(); ++edge) {
        const std::string& roadName = graph.edgeRoadName(static_cast<int>(edge));
        const std::string& highway = graph.edgeHighway(static_cast<int>(edge));
        const std::string& wayId = graph.edgeOsmWayId(static_cast<int>(edge));
        auto [nameIt, nameInserted] = roadNameIndex.emplace(roadName, static_cast<int>(roadNames.size()));
        if (nameInserted) roadNames.push_back(roadName);
        auto [classIt, classInserted] = highwayIndex.emplace(highway, static_cast<int>(highwayNames.size()));
        if (classInserted) highwayNames.push_back(highway);
        auto [wayIt, wayInserted] = wayIndex.emplace(wayId, static_cast<int>(wayIds.size()));
        if (wayInserted) wayIds.push_back(wayId);
        edges.push_back(json::array({
            graph.edgeEndA(static_cast<int>(edge)),
            graph.edgeEndB(static_cast<int>(edge)),
            static_cast<int>(edge),
            nameIt->second,
            classIt->second,
            graph.edgeBidirectional(static_cast<int>(edge)),
            graph.edgeDistanceKm(static_cast<int>(edge)),
            wayIt->second
        }));
    }
    geometry["points"] = std::move(points);
    geometry["edges"] = std::move(edges);
    geometry["roadNames"] = roadNames;
    geometry["highways"] = highwayNames;
    geometry["wayIds"] = wayIds;
    geometry["source"] = dataset.roadNetworkSource;
    geometry["attribution"] = dataset.roadNetworkAttribution;
    geometry["license"] = dataset.roadNetworkLicense;
    geometry["junctionCount"] = graph.vertexCount();
    geometry["segmentCount"] = graph.roadCount();
    body["roadGeometry"] = std::move(geometry);
    sendJson(response, 200, body);
}

void ApiServer::handleAmbulances(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    json list = json::array();
    for (const Ambulance& ambulance : manager.ambulances()) {
        list.push_back(ambulanceToJson(manager, ambulance));
    }
    json body = json::object();
    body["ambulances"] = list;
    sendJson(response, 200, body);
}

// GET /api/hospitals[?emergencyId=EM-0001]
//   with emergencyId -> DispatchManager::hospitalOptions() (Dijkstra per hospital)
void ApiServer::handleHospitals(const httplib::Request& request, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    json list = json::array();

    if (request.has_param("emergencyId")) {
        const std::string emergencyId = request.get_param_value("emergencyId");
        if (!checkQueryLength(emergencyId, "emergencyId", response)) return;

        std::vector<HospitalOption> options;
        const OpResult result = manager.hospitalOptions(emergencyId, options);
        if (!result.ok) {
            sendOpError(response, result);
            return;
        }
        for (const HospitalOption& option : options) {
            json item = json::object();
            item["id"] = option.hospitalId;
            item["name"] = option.name;
            item["locationId"] = option.locationId;
            item["locationName"] = locationRef(manager.graph(), option.locationId).at("name");
            item["reachable"] = option.reachable;
            item["eligible"] = option.eligible;
            item["specialties"] = option.specialties;
            item["suitabilityReason"] = option.eligible ? json(nullptr) :
                json("Does not support " + manager.findEmergency(emergencyId)->emergencyType + " emergencies");
            item["distanceKm"] = option.reachable ? json(roundKm(option.distanceKm)) : json(nullptr);
            item["estimatedMinutes"] =
                option.reachable ? json(roundMinutes(option.estimatedMinutes)) : json(nullptr);
            item["route"] = routeLocations(manager.graph(), option.routeLocationIds);
            item["fare"] = option.reachable && option.eligible ? json({
                {"currency", "PKR"}, {"baseFare", option.fare.basePkr},
                {"distanceCharge", option.fare.distancePkr},
                {"timeCharge", option.fare.timePkr}, {"total", option.fare.totalPkr},
                {"estimated", true}
            }) : json(nullptr);
            list.push_back(item);
        }
    } else {
        for (const Hospital& hospital : manager.hospitals()) {
            json item = json::object();
            item["id"] = hospital.id;
            item["name"] = hospital.name;
            item["locationId"] = hospital.locationId;
            item["locationName"] = locationRef(manager.graph(), hospital.locationId).at("name");
            item["specialties"] = hospital.specialties;
            list.push_back(item);
        }
    }
    json body = json::object();
    body["hospitals"] = list;
    if (request.has_param("emergencyId")) {
        body["estimateNote"] = kEstimateNote;
    }
    sendJson(response, 200, body);
}

// GET /api/emergencies[?status=Pending]
void ApiServer::handleListEmergencies(const httplib::Request& request, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();

    bool filterByStatus = false;
    EmergencyStatus wantedStatus = EmergencyStatus::Pending;
    if (request.has_param("status")) {
        if (!statusFromString(request.get_param_value("status"), wantedStatus)) {
            sendError(response, 400, errors::kInvalidStatus,
                      "Status must be Pending, Assigned, EnRoute or Completed.");
            return;
        }
        filterByStatus = true;
    }

    const std::unordered_map<std::string, int> positions = queuePositions(manager);
    json list = json::array();
    for (const Emergency& emergency : manager.allEmergencies()) {
        if (!filterByStatus || emergency.status == wantedStatus) {
            list.push_back(emergencyToJson(manager, emergency, positions));
        }
    }
    json body = json::object();
    body["count"] = list.size();
    body["emergencies"] = list;
    sendJson(response, 200, body);
}

// GET /api/emergencies/next -> DispatchManager::nextEmergency() (heap peek, O(1))
void ApiServer::handleNextEmergency(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    const std::optional<Emergency> next = manager.nextEmergency();
    const std::unordered_map<std::string, int> positions = queuePositions(manager);

    json body = json::object();
    body["emergency"] = next.has_value() ? emergencyToJson(manager, *next, positions) : json(nullptr);
    body["queueLength"] = positions.size();
    body["message"] = next.has_value() ? "Highest-priority waiting emergency (equal priority: oldest first)."
                                       : "No emergencies are waiting.";
    sendJson(response, 200, body);
}

void ApiServer::handleGetEmergency(const httplib::Request& request, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    const std::string emergencyId = request.matches[1].str();

    const Emergency* emergency = manager.findEmergency(emergencyId);
    if (emergency == nullptr) {
        sendError(response, 404, errors::kEmergencyNotFound,
                  "Emergency '" + emergencyId + "' does not exist.");
        return;
    }
    sendJson(response, 200, emergencyToJson(manager, *emergency, queuePositions(manager)));
}

// GET /api/routes?from=A&to=B            -> DispatchManager::findRoute() (Dijkstra)
// GET /api/routes?emergencyId=EM-0001    -> routes stored when the emergency was assigned
void ApiServer::handleRoutes(const httplib::Request& request, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();

    const bool hasFrom = request.has_param("from");
    const bool hasTo = request.has_param("to");
    const bool hasEmergency = request.has_param("emergencyId");

    if (hasEmergency && (hasFrom || hasTo)) {
        sendError(response, 400, errors::kInvalidField,
                  "Use either 'emergencyId' or 'from' and 'to', not both.");
        return;
    }

    if (hasEmergency) {
        const std::string emergencyId = request.get_param_value("emergencyId");
        if (!checkQueryLength(emergencyId, "emergencyId", response)) return;
        const Emergency* emergency = manager.findEmergency(emergencyId);
        if (emergency == nullptr) {
            sendError(response, 404, errors::kEmergencyNotFound,
                      "Emergency '" + emergencyId + "' does not exist.");
            return;
        }
        json body = json::object();
        body["emergencyId"] = emergency->id;
        body["incidentLocation"] = locationRef(manager.graph(), emergency->locationId);
        body["ambulanceRoute"] = emergency->assignedAmbulanceId.empty()
            ? json(nullptr)
            : routeObject(manager, emergency->ambulanceDistanceKm, emergency->ambulanceRoute);
        body["hospitalRoute"] = emergency->hospitalId.empty()
            ? json(nullptr)
            : routeObject(manager, emergency->hospitalDistanceKm, emergency->hospitalRoute);
        body["estimateNote"] = kEstimateNote;
        sendJson(response, 200, body);
        return;
    }

    if (!hasFrom || !hasTo) {
        sendError(response, 400, errors::kInvalidField,
                  "Provide ?from=<locationId>&to=<locationId> or ?emergencyId=<id>.");
        return;
    }
    const std::string fromId = request.get_param_value("from");
    const std::string toId = request.get_param_value("to");
    if (!checkQueryLength(fromId, "from", response) || !checkQueryLength(toId, "to", response)) return;

    RouteInfo route;
    const OpResult result = manager.findRoute(fromId, toId, route);
    if (!result.ok) {
        sendOpError(response, result);  // unknown location id -> 400
        return;
    }
    json body = json::object();
    body["from"] = locationRef(manager.graph(), route.fromLocationId);
    body["to"] = locationRef(manager.graph(), route.toLocationId);
    body["reachable"] = route.reachable;
    body["distanceKm"] = route.reachable ? json(roundKm(route.distanceKm)) : json(nullptr);
    body["estimatedMinutes"] = route.reachable ? json(roundMinutes(route.estimatedMinutes)) : json(nullptr);
    body["route"] = routeLocations(manager.graph(), route.routeLocationIds);
    body["estimateNote"] = kEstimateNote;
    sendJson(response, 200, body);
}

// ===========================================================================
// Endpoints that change data (each one saves the state afterwards)
// ===========================================================================

// POST /api/emergencies -> DispatchManager::registerEmergency() -> heap insert, O(log n)
void ApiServer::handleCreateEmergency(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;

    std::string locationId;
    std::string description;
    std::string priorityText;
    std::string emergencyType = "General";
    if (!readIdField(body, "locationId", response, locationId)) return;
    if (!readRequiredString(body, "description", response, description)) return;
    if (!readRequiredString(body, "priority", response, priorityText)) return;
    if (body.contains("emergencyType") && !readRequiredString(body, "emergencyType", response, emergencyType)) return;

    Priority priority = Priority::Low;
    if (!priorityFromString(priorityText, priority)) {
        sendError(response, 400, errors::kInvalidPriority, "Priority must be High, Medium or Low.");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();

    Emergency created;
    const OpResult result = manager.registerEmergency(locationId, description, priority, created, emergencyType);
    if (!result.ok) {
        sendOpError(response, result);  // unknown location, bad description, ...
        return;
    }
    if (!persistOrFail(response)) return;

    response.set_header("Location", "/api/emergencies/" + created.id);
    sendJson(response, 201, emergencyToJson(manager, created, queuePositions(manager)));
}

// POST /api/dispatch/recommend  {"emergencyId": "EM-0001"}  (field optional = "the next one")
//   -> DispatchManager::recommend(): Dijkstra once per available ambulance. Changes nothing.
void ApiServer::handleRecommend(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, true)) return;

    std::string emergencyId;  // empty = use the emergency at the head of the queue
    if (body.contains("emergencyId") && !body.at("emergencyId").is_null()) {
        if (!readIdField(body, "emergencyId", response, emergencyId)) return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();

    Recommendation recommendation;
    const OpResult result = manager.recommend(emergencyId, recommendation);
    if (!result.ok) {
        sendOpError(response, result);
        return;
    }

    json candidates = json::array();
    for (const AmbulanceCandidate& candidate : recommendation.candidates) {
        candidates.push_back(candidateToJson(manager, candidate));
    }
    json excluded = json::array();
    for (const ExcludedAmbulance& item : recommendation.excluded) {
        json entry = json::object();
        entry["ambulanceId"] = item.ambulanceId;
        entry["reason"] = item.reason;
        excluded.push_back(entry);
    }

    json out = json::object();
    out["emergencyId"] = recommendation.emergencyId;
    const Emergency* emergency = manager.findEmergency(recommendation.emergencyId);
    out["incidentLocation"] = emergency == nullptr ? json(nullptr)
                                                   : locationRef(manager.graph(), emergency->locationId);
    out["recommendationFound"] = recommendation.found;
    out["recommended"] = recommendation.found ? candidateToJson(manager, recommendation.recommended)
                                              : json(nullptr);
    out["candidates"] = candidates;
    out["excluded"] = excluded;
    out["message"] = recommendation.message;
    out["explanation"] = recommendation.explanation;
    out["selectionRule"] = "1. lowest traffic-adjusted ETA; 2. shortest route distance; 3. lowest ambulance id";
    out["tieBreak"] = recommendation.tieBreak;
    out["closestByDistanceId"] = recommendation.closestByDistanceId.empty()
        ? json(nullptr) : json(recommendation.closestByDistanceId);
    out["trafficChangedWinner"] = recommendation.trafficChangedWinner;
    out["trace"] = recommendation.found ? traceToJson(manager, recommendation.trace) : json(nullptr);
    out["estimateNote"] = kEstimateNote;
    sendJson(response, 200, out);
}

// POST /api/dispatch/confirm {"emergencyId": "...", "ambulanceId": "..."}
//   -> DispatchManager::confirmAssignment(): re-validates everything, runs Dijkstra again,
//      removes the emergency from the heap (extractNext) and marks the ambulance Busy.
void ApiServer::handleConfirm(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;

    std::string emergencyId;
    std::string ambulanceId;
    if (!readIdField(body, "emergencyId", response, emergencyId)) return;
    if (!readIdField(body, "ambulanceId", response, ambulanceId)) return;

    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();

    Emergency updated;
    const OpResult result = manager.confirmAssignment(emergencyId, ambulanceId, updated);
    if (!result.ok) {
        sendOpError(response, result);  // 404 / 409 with a clear message
        return;
    }
    if (!persistOrFail(response)) return;

    json out = json::object();
    out["message"] = "Ambulance " + ambulanceId + " assigned to " + emergencyId + ".";
    out["emergency"] = emergencyToJson(manager, updated, queuePositions(manager));
    const Ambulance* ambulance = manager.findAmbulance(ambulanceId);
    out["ambulance"] = ambulance == nullptr ? json(nullptr) : ambulanceToJson(manager, *ambulance);
    sendJson(response, 200, out);
}

// PUT /api/emergencies/{id}/hospital {"hospitalId": "H01"} -> DispatchManager::selectHospital()
void ApiServer::handleSelectHospital(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;
    std::string hospitalId;
    if (!readIdField(body, "hospitalId", response, hospitalId)) return;

    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();
    const std::string emergencyId = request.matches[1].str();

    Emergency updated;
    const OpResult result = manager.selectHospital(emergencyId, hospitalId, updated);
    if (!result.ok) {
        sendOpError(response, result);
        return;
    }
    if (!persistOrFail(response)) return;

    json out = json::object();
    out["emergency"] = emergencyToJson(manager, updated, queuePositions(manager));
    sendJson(response, 200, out);
}

// PATCH /api/emergencies/{id}/status {"status": "EnRoute" | "Completed"}
//   -> DispatchManager::updateStatus(): enforces the allowed transitions.
void ApiServer::handleUpdateStatus(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;
    std::string statusText;
    if (!readRequiredString(body, "status", response, statusText)) return;

    EmergencyStatus target = EmergencyStatus::Pending;
    if (!statusFromString(statusText, target)) {
        sendError(response, 400, errors::kInvalidStatus,
                  "Status must be Pending, Assigned, EnRoute or Completed.");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();
    const std::string emergencyId = request.matches[1].str();

    Emergency updated;
    const OpResult result = manager.updateStatus(emergencyId, target, updated);
    if (!result.ok) {
        sendOpError(response, result);
        return;
    }
    if (!persistOrFail(response)) return;

    json out = json::object();
    out["emergency"] = emergencyToJson(manager, updated, queuePositions(manager));
    const Ambulance* ambulance = manager.findAmbulance(updated.assignedAmbulanceId);
    out["ambulance"] = ambulance == nullptr ? json(nullptr) : ambulanceToJson(manager, *ambulance);
    sendJson(response, 200, out);
}

// POST /api/admin/reset {"confirm": true}  -> clears all emergencies (explicit confirmation required)
void ApiServer::handleReset(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;
    if (!body.contains("confirm") || !body.at("confirm").is_boolean() || !body.at("confirm").get<bool>()) {
        sendError(response, 400, errors::kInvalidField,
                  "Send {\"confirm\": true} to reset the simulation. All emergencies will be deleted.");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    app_.manager().resetState();
    if (!persistOrFail(response)) return;

    json out = json::object();
    out["message"] = "The simulation was reset: emergencies deleted, ambulances available, traffic Clear.";
    sendJson(response, 200, out);
}

// ===========================================================================
// Simulated traffic, Dijkstra trace, settings
// ===========================================================================

namespace {

json trafficRoadToJson(const DispatchManager& manager, int edgeId) {
    const Graph& graph = manager.graph();
    const std::string fromId = graph.idOf(graph.edgeEndA(edgeId));
    const std::string toId = graph.idOf(graph.edgeEndB(edgeId));
    const TrafficLevel level = manager.trafficOnRoad(edgeId);

    json item = json::object();
    item["roadId"] = edgeId;
    item["from"] = locationRef(graph, fromId);
    item["to"] = locationRef(graph, toId);
    item["distanceKm"] = graph.edgeDistanceKm(edgeId);
    item["roadName"] = graph.edgeRoadName(edgeId);
    item["highway"] = graph.edgeHighway(edgeId);
    item["maxSpeedKmh"] = graph.edgeMaxSpeedKmh(edgeId) > 0.0 ? json(graph.edgeMaxSpeedKmh(edgeId)) : json(nullptr);
    item["bidirectional"] = graph.edgeBidirectional(edgeId);
    item["verified"] = false;
    item["level"] = trafficLevelToString(level);
    item["multiplier"] = level == TrafficLevel::Blocked ? json(nullptr) : json(trafficMultiplier(level));
    return item;
}

json trafficSummaryToJson(const DispatchManager& manager) {
    const DashboardStats stats = manager.stats();
    json counts = json::object();
    counts["roads"] = stats.roads;
    counts["moderate"] = stats.roadsModerate;
    counts["heavy"] = stats.roadsHeavy;
    counts["blocked"] = stats.roadsBlocked;
    counts["clear"] = stats.roads - stats.roadsModerate - stats.roadsHeavy - stats.roadsBlocked;
    return counts;
}

}  // namespace

// GET /api/traffic -> every road with its simulated traffic level
void ApiServer::handleGetTraffic(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    json roads = json::array();
    const bool compactTrafficList = manager.graph().roadCount() > 2000;
    for (std::size_t edge = 0; edge < manager.graph().roadCount(); ++edge) {
        // On the OSM network, return only non-clear overrides. The summary still
        // reports totals for every segment, avoiding a multi-megabyte response
        // every time the browser refreshes its dashboard.
        if (compactTrafficList && manager.trafficOnRoad(static_cast<int>(edge)) == TrafficLevel::Clear) continue;
        roads.push_back(trafficRoadToJson(manager, static_cast<int>(edge)));
    }
    json levels = json::array();
    for (TrafficLevel level : {TrafficLevel::Clear, TrafficLevel::Moderate, TrafficLevel::Heavy, TrafficLevel::Blocked}) {
        json item = json::object();
        item["name"] = trafficLevelToString(level);
        item["multiplier"] = level == TrafficLevel::Blocked ? json(nullptr) : json(trafficMultiplier(level));
        levels.push_back(item);
    }
    json body = json::object();
    body["notice"] = kTrafficNotice;
    body["roads"] = roads;
    body["roadsAreOverridesOnly"] = compactTrafficList;
    body["levels"] = levels;
    body["presets"] = json::array({"clear", "moderate", "heavy", "rush_hour"});
    body["summary"] = trafficSummaryToJson(manager);
    sendJson(response, 200, body);
}

// PUT /api/traffic {"roadId": 3, "level": "Heavy"}  or  {"from": "N10", "to": "N11", "level": "Blocked"}
void ApiServer::handleSetTraffic(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;

    std::string levelText;
    if (!readRequiredString(body, "level", response, levelText)) return;
    TrafficLevel level = TrafficLevel::Clear;
    if (!trafficLevelFromString(levelText, level)) {
        sendError(response, 400, errors::kInvalidTraffic, "Traffic must be Clear, Moderate, Heavy or Blocked.");
        return;
    }

    const bool hasRoadId = body.contains("roadId");
    const bool hasEnds = body.contains("from") || body.contains("to");
    if (hasRoadId == hasEnds) {
        sendError(response, 400, errors::kInvalidField, "Send either 'roadId' or both 'from' and 'to'.");
        return;
    }

    std::string fromId;
    std::string toId;
    int roadId = -1;
    if (hasRoadId) {
        if (!body.at("roadId").is_number_integer()) {
            sendError(response, 400, errors::kInvalidField, "Field 'roadId' must be a whole number.");
            return;
        }
        const long long value = body.at("roadId").get<long long>();
        roadId = value >= 0 && value <= 1000000 ? static_cast<int>(value) : -1;
    } else if (!readIdField(body, "from", response, fromId) || !readIdField(body, "to", response, toId)) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();
    const OpResult result = hasRoadId ? manager.setTraffic(roadId, level)
                                      : manager.setTrafficBetween(fromId, toId, level);
    if (!result.ok) {
        sendOpError(response, result);
        return;
    }
    if (!persistOrFail(response)) return;

    if (!hasRoadId) {
        roadId = manager.graph().edgeIdBetween(manager.graph().indexOf(fromId), manager.graph().indexOf(toId));
    }
    json out = json::object();
    out["road"] = trafficRoadToJson(manager, roadId);
    out["summary"] = trafficSummaryToJson(manager);
    out["notice"] = kTrafficNotice;
    sendJson(response, 200, out);
}

// POST /api/traffic/preset {"preset": "rush_hour"}
void ApiServer::handleTrafficPreset(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;
    std::string preset;
    if (!readRequiredString(body, "preset", response, preset)) return;
    if (preset.size() > kMaxIdLength) {
        sendError(response, 400, errors::kInvalidField, "Field 'preset' is too long.");
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();
    const OpResult result = manager.applyTrafficPreset(preset);
    if (!result.ok) {
        sendOpError(response, result);
        return;
    }
    if (!persistOrFail(response)) return;
    json out = json::object();
    out["message"] = "Traffic preset '" + preset + "' applied.";
    out["summary"] = trafficSummaryToJson(manager);
    out["notice"] = kTrafficNotice;
    sendJson(response, 200, out);
}

// POST /api/traffic/reset -> every road Clear again
void ApiServer::handleTrafficReset(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();
    manager.resetTraffic();
    if (!persistOrFail(response)) return;
    json out = json::object();
    out["message"] = "All roads are Clear again.";
    out["summary"] = trafficSummaryToJson(manager);
    sendJson(response, 200, out);
}

// GET /api/dijkstra/trace?from=N06&to=N10 -> the route AND the real step-by-step Dijkstra trace
void ApiServer::handleTrace(const httplib::Request& request, httplib::Response& response) {
    if (!request.has_param("from") || !request.has_param("to")) {
        sendError(response, 400, errors::kInvalidField, "Provide ?from=<locationId>&to=<locationId>.");
        return;
    }
    const std::string fromId = request.get_param_value("from");
    const std::string toId = request.get_param_value("to");
    if (!checkQueryLength(fromId, "from", response) || !checkQueryLength(toId, "to", response)) return;

    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    RouteTrace route;
    const OpResult result = manager.dijkstraTrace(fromId, toId, route);
    if (!result.ok) {
        sendOpError(response, result);
        return;
    }
    json out = json::object();
    out["from"] = locationRef(manager.graph(), route.fromLocationId);
    out["to"] = locationRef(manager.graph(), route.toLocationId);
    out["reachable"] = route.reachable;
    out["distanceKm"] = route.reachable ? json(roundKm(route.distanceKm)) : json(nullptr);
    out["trafficCostKm"] = route.reachable ? json(roundKm(route.costKm)) : json(nullptr);
    out["estimatedMinutes"] = route.reachable ? json(roundMinutes(route.estimatedMinutes)) : json(nullptr);
    out["route"] = routeLocations(manager.graph(), route.routeLocationIds);
    out["segments"] = segmentsToJson(manager, route.segments);
    out["trace"] = traceToJson(manager, route.trace);
    out["estimateNote"] = kEstimateNote;
    sendJson(response, 200, out);
}

// GET /api/settings, PUT /api/settings {"timeScale": 30}
void ApiServer::handleGetSettings(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    const DispatchManager& manager = app_.manager();
    json body = json::object();
    body["timeScale"] = manager.timeScale();
    body["timeScaleMin"] = kMinTimeScale;
    body["timeScaleMax"] = kMaxTimeScale;
    body["paused"] = manager.paused();
    body["assumedAverageSpeedKmh"] = manager.assumedSpeedKmh();
    body["note"] = "Simulated trips run timeScale times faster than real time so a demo stays short.";
    sendJson(response, 200, body);
}

void ApiServer::handleSetSettings(const httplib::Request& request, httplib::Response& response) {
    json body;
    if (!parseJsonBody(request, response, body, false)) return;
    if (!body.contains("timeScale") || !body.at("timeScale").is_number()) {
        sendError(response, 400, errors::kInvalidField, "Field 'timeScale' is required and must be a number.");
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();
    const OpResult result = manager.setTimeScale(body.at("timeScale").get<double>());
    if (!result.ok) {
        sendOpError(response, result);
        return;
    }
    if (!persistOrFail(response)) return;
    json out = json::object();
    out["timeScale"] = manager.timeScale();
    sendJson(response, 200, out);
}


// ===========================================================================
// Simulation clock: status (cheap enough to poll several times a second), pause, resume
// ===========================================================================

namespace {
json simulationToJson(const DispatchManager& manager) {
    json body = json::object();
    body["paused"] = manager.paused();
    body["timeScale"] = manager.timeScale();
    body["simMinutes"] = std::round(manager.simulationMinutes() * 1000.0) / 1000.0;
    json trips = json::array();
    for (const Emergency& emergency : manager.allEmergencies()) {
        if (emergency.status != EmergencyStatus::Assigned && emergency.status != EmergencyStatus::EnRoute) continue;
        json item = json::object();
        item["emergencyId"] = emergency.id;
        item["status"] = statusToString(emergency.status);
        item["ambulanceId"] = emergency.assignedAmbulanceId;
        item["trip"] = tripToJson(manager, emergency);
        trips.push_back(item);
    }
    body["trips"] = trips;
    body["note"] = "Positions are SIMULATED, calculated from the simulation clock. There is no GPS.";
    return body;
}
}  // namespace

// GET /api/simulation -> clock state + position of every active trip
void ApiServer::handleSimulation(const httplib::Request&, httplib::Response& response) {
    std::lock_guard<std::mutex> lock(mutex_);
    sendJson(response, 200, simulationToJson(app_.manager()));
}

// POST /api/simulation/pause and /resume (harmless to repeat)
void ApiServer::handlePause(const httplib::Request&, httplib::Response& response, bool pause) {
    std::lock_guard<std::mutex> lock(mutex_);
    DispatchManager& manager = app_.manager();
    if (pause) manager.pauseSimulation(); else manager.resumeSimulation();
    if (!persistOrFail(response)) return;
    sendJson(response, 200, simulationToJson(manager));
}

}  // namespace resq
