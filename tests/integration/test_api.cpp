// test_api.cpp - integration tests: real HTTP requests against the real server.
//
// The test writes its OWN small data files (the same synthetic network as the
// unit tests) into a temporary folder, starts the server on a free port, and
// then calls every endpoint, including the error cases.
//
//   A --2-- B --3-- C --1-- D --4-- E --2-- F      G (isolated)
//   |_______10_______|       B ---------20--------- E
//   Ambulances: AMB-01@A  AMB-02@C  AMB-03@F  AMB-04@G(isolated)
//   Hospitals:  H1@B  H2@E  H3@G(isolated)
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>

#include "TestHelper.h"
#include "httplib.h"
#include "nlohmann/json.hpp"
#include "resq/api/ApiServer.h"
#include "resq/app/Application.h"

#ifndef RESQ_FRONTEND_DIR
#define RESQ_FRONTEND_DIR "frontend"
#endif

using namespace resq;
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

// ---------------------------------------------------------------------------
// Test fixtures
// ---------------------------------------------------------------------------

const char* const kMapJson = R"({
  "schemaVersion": 1,
  "simulation": { "assumedAverageSpeedKmh": 30.0 },
  "locations": [
    {"id":"A","name":"Place A","verified":true}, {"id":"B","name":"Place B","verified":true},
    {"id":"C","name":"Place C","verified":true}, {"id":"D","name":"Place D","verified":true},
    {"id":"E","name":"Place E","verified":true}, {"id":"F","name":"Place F","verified":true},
    {"id":"G","name":"Place G","verified":true}
  ],
  "roads": [
    {"from":"A","to":"B","distanceKm":2.0,"verified":true}, {"from":"B","to":"C","distanceKm":3.0,"verified":true},
    {"from":"A","to":"C","distanceKm":10.0,"verified":true}, {"from":"C","to":"D","distanceKm":1.0,"verified":true},
    {"from":"D","to":"E","distanceKm":4.0,"verified":true}, {"from":"B","to":"E","distanceKm":20.0,"verified":true},
    {"from":"E","to":"F","distanceKm":2.0,"verified":true}
  ]
})";
const char* const kHospitalsJson = R"({"hospitals":[
  {"id":"H1","name":"Hospital 1","locationId":"B"}, {"id":"H2","name":"Hospital 2","locationId":"E"},
  {"id":"H3","name":"Hospital 3","locationId":"G"}]})";
const char* const kAmbulancesJson = R"({"ambulances":[
  {"id":"AMB-01","baseLocationId":"A"}, {"id":"AMB-02","baseLocationId":"C"},
  {"id":"AMB-03","baseLocationId":"F"}, {"id":"AMB-04","baseLocationId":"G"}]})";

void writeFile(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

void writeDataFolder(const fs::path& folder, const std::string& mapText = kMapJson) {
    writeFile(folder / "map.json", mapText);
    writeFile(folder / "hospitals.json", kHospitalsJson);
    writeFile(folder / "ambulances.json", kAmbulancesJson);
}

struct Reply {
    int status = 0;
    json body;
    std::string raw;
};

Reply toReply(const httplib::Result& result) {
    Reply reply;
    if (result) {
        reply.status = result->status;
        reply.raw = result->body;
        reply.body = json::parse(result->body, nullptr, false);
    }
    return reply;
}

// Starts a server (on a free port) and gives simple request helpers.
class TestServer {
public:
    ~TestServer() { stop(); }

    bool start(const fs::path& dataDir, const fs::path& statePath) {
        const OpResult started = application_.initialize(dataDir.string(), statePath.string());
        if (!started.ok) {
            std::cerr << "    start-up failed: " << started.message << "\n";
            return false;
        }
        ServerConfig config;
        config.host = "127.0.0.1";
        config.port = 0;  // any free port
        config.frontendDir = RESQ_FRONTEND_DIR;
        config.maxBodyBytes = 2048;
        server_ = std::make_unique<ApiServer>(application_, config);
        if (!server_->bind()) return false;
        thread_ = std::thread([this]() { server_->serve(); });
        client_ = std::make_unique<httplib::Client>("127.0.0.1", server_->port());
        client_->set_connection_timeout(3);
        client_->set_read_timeout(5);
        return true;
    }

    void stop() {
        if (server_) server_->stop();
        if (thread_.joinable()) thread_.join();
        client_.reset();
        server_.reset();
    }

    Reply get(const std::string& path) { return toReply(client_->Get(path)); }
    Reply post(const std::string& path, const std::string& body) {
        return toReply(client_->Post(path, body, "application/json"));
    }
    Reply put(const std::string& path, const std::string& body) {
        return toReply(client_->Put(path, body, "application/json"));
    }
    Reply patch(const std::string& path, const std::string& body) {
        return toReply(client_->Patch(path, body, "application/json"));
    }
    Application& application() { return application_; }

private:
    Application application_;
    std::unique_ptr<ApiServer> server_;
    std::unique_ptr<httplib::Client> client_;
    std::thread thread_;
};

TestServer* gServer = nullptr;
fs::path gStatePath;
std::string gFirstId, gSecondId, gThirdId;  // e1 (High @D), e2 (Low @A), e3 (High @B)

std::string errorCode(const Reply& reply) {
    if (!reply.body.contains("error")) return "";
    return reply.body.at("error").at("code").get<std::string>();
}

std::string emergencyBody(const std::string& location, const std::string& description,
                          const std::string& priority) {
    json body = json::object();
    body["locationId"] = location;
    body["description"] = description;
    body["priority"] = priority;
    return body.dump();
}

std::string idBody(const char* field, const std::string& value) {
    json body = json::object();
    body[field] = value;
    return body.dump();
}

std::string confirmBody(const std::string& emergencyId, const std::string& ambulanceId) {
    json body = json::object();
    body["emergencyId"] = emergencyId;
    body["ambulanceId"] = ambulanceId;
    return body.dump();
}

std::string statusBody(const std::string& status) { return idBody("status", status); }

// ---------------------------------------------------------------------------
// Tests (they run in this order; later tests build on earlier state)
// ---------------------------------------------------------------------------

void staticFilesHealthAndUnknownPaths() {
    const Reply page = gServer->get("/");
    CHECK_EQ(page.status, 200);
    CHECK(page.raw.find("ResQ") != std::string::npos);

    const Reply health = gServer->get("/api/health");
    CHECK_EQ(health.status, 200);
    CHECK_EQ(health.body.at("status").get<std::string>(), std::string("ok"));

    const Reply unknown = gServer->get("/api/does-not-exist");
    CHECK_EQ(unknown.status, 404);
    CHECK_EQ(errorCode(unknown), std::string("NOT_FOUND"));
}

void readEndpointsOnAnEmptySystem() {
    const Reply dashboard = gServer->get("/api/dashboard");
    CHECK_EQ(dashboard.status, 200);
    CHECK_EQ(dashboard.body.at("counts").at("pending").get<int>(), 0);
    CHECK_EQ(dashboard.body.at("counts").at("ambulancesAvailable").get<int>(), 4);
    CHECK_EQ(dashboard.body.at("counts").at("locations").get<int>(), 7);
    CHECK_EQ(dashboard.body.at("counts").at("roads").get<int>(), 7);
    CHECK(dashboard.body.at("nextEmergency").is_null());
    CHECK(dashboard.body.at("dataStatus").at("allVerified").get<bool>());
    CHECK(dashboard.body.at("simulation").get<bool>());
    CHECK_EQ(dashboard.body.at("limits").at("descriptionMaxLength").get<int>(), 200);

    const Reply map = gServer->get("/api/map");
    CHECK_EQ(map.status, 200);
    CHECK_EQ(map.body.at("locations").size(), static_cast<std::size_t>(7));
    CHECK_EQ(map.body.at("roads").size(), static_cast<std::size_t>(7));
    CHECK(map.body.contains("roadGeometry"));
    CHECK_EQ(map.body.at("roadGeometry").at("points").size(), static_cast<std::size_t>(7));
    CHECK_EQ(map.body.at("roadGeometry").at("edges").size(), static_cast<std::size_t>(7));
    CHECK(map.body.at("roadGeometry").contains("wayIds"));

    const Reply ambulances = gServer->get("/api/ambulances");
    CHECK_EQ(ambulances.status, 200);
    CHECK_EQ(ambulances.body.at("ambulances").size(), static_cast<std::size_t>(4));
    CHECK_EQ(ambulances.body.at("ambulances").at(0).at("status").get<std::string>(), std::string("Available"));

    const Reply hospitals = gServer->get("/api/hospitals");
    CHECK_EQ(hospitals.status, 200);
    CHECK_EQ(hospitals.body.at("hospitals").size(), static_cast<std::size_t>(3));

    const Reply list = gServer->get("/api/emergencies");
    CHECK_EQ(list.status, 200);
    CHECK_EQ(list.body.at("count").get<int>(), 0);

    const Reply next = gServer->get("/api/emergencies/next");
    CHECK_EQ(next.status, 200);
    CHECK(next.body.at("emergency").is_null());
    CHECK_EQ(next.body.at("queueLength").get<int>(), 0);
}

void routesEndpoint() {
    const Reply route = gServer->get("/api/routes?from=A&to=F");
    CHECK_EQ(route.status, 200);
    CHECK(route.body.at("reachable").get<bool>());
    CHECK_EQ(route.body.at("distanceKm").get<double>(), 12.0);
    CHECK_EQ(route.body.at("route").at(0).at("id").get<std::string>(), std::string("A"));
    CHECK_EQ(route.body.at("route").at(route.body.at("route").size() - 1).at("id").get<std::string>(),
             std::string("F"));

    const Reply disconnected = gServer->get("/api/routes?from=A&to=G");
    CHECK_EQ(disconnected.status, 200);
    CHECK(!disconnected.body.at("reachable").get<bool>());
    CHECK(disconnected.body.at("distanceKm").is_null());

    CHECK_EQ(errorCode(gServer->get("/api/routes?from=A&to=NOPE")), std::string("UNKNOWN_LOCATION"));
    CHECK_EQ(gServer->get("/api/routes?from=A&to=NOPE").status, 400);
    CHECK_EQ(gServer->get("/api/routes").status, 400);
    CHECK_EQ(gServer->get("/api/routes?from=A").status, 400);
    CHECK_EQ(gServer->get("/api/routes?emergencyId=EM-9999").status, 404);
    CHECK_EQ(gServer->get("/api/routes?emergencyId=EM-1&from=A&to=B").status, 400);
}

void createEmergencyRejectsInvalidRequests() {
    const Reply malformed = gServer->post("/api/emergencies", "{ this is not json");
    CHECK_EQ(malformed.status, 400);
    CHECK_EQ(errorCode(malformed), std::string("MALFORMED_JSON"));
    CHECK_EQ(gServer->post("/api/emergencies", "").status, 400);
    CHECK_EQ(gServer->post("/api/emergencies", "[1,2,3]").status, 400);

    const Reply empty = gServer->post("/api/emergencies", "{}");
    CHECK_EQ(empty.status, 400);
    CHECK_EQ(errorCode(empty), std::string("INVALID_FIELD"));

    const Reply unknownLocation = gServer->post("/api/emergencies", emergencyBody("NOWHERE", "x", "High"));
    CHECK_EQ(unknownLocation.status, 400);
    CHECK_EQ(errorCode(unknownLocation), std::string("UNKNOWN_LOCATION"));

    const Reply badPriority = gServer->post("/api/emergencies", emergencyBody("A", "x", "urgent"));
    CHECK_EQ(badPriority.status, 400);
    CHECK_EQ(errorCode(badPriority), std::string("INVALID_PRIORITY"));

    CHECK_EQ(gServer->post("/api/emergencies",
                           R"({"locationId":"A","description":"x","priority":3})").status, 400);
    CHECK_EQ(gServer->post("/api/emergencies", emergencyBody("A", "   ", "High")).status, 400);
    CHECK_EQ(gServer->post("/api/emergencies", emergencyBody("A", std::string(201, 'x'), "High")).status, 400);

    // The body limit of this test server is 2048 bytes. The server answers 413; on some
    // platforms it may close the connection first (status 0), so both count as "refused".
    const int tooLargeStatus =
        gServer->post("/api/emergencies", emergencyBody("A", std::string(3000, 'x'), "High")).status;
    CHECK(tooLargeStatus == 413 || tooLargeStatus == 0);

    // Nothing was stored by any of the rejected requests.
    CHECK_EQ(gServer->get("/api/emergencies").body.at("count").get<int>(), 0);
}

void createEmergenciesAndReadThemBack() {
    const Reply first = gServer->post("/api/emergencies", emergencyBody("D", "First emergency", "High"));
    CHECK_EQ(first.status, 201);
    CHECK_EQ(first.body.at("priority").get<std::string>(), std::string("High"));
    CHECK_EQ(first.body.at("status").get<std::string>(), std::string("Pending"));
    CHECK_EQ(first.body.at("locationName").get<std::string>(), std::string("Place D"));
    gFirstId = first.body.at("id").get<std::string>();

    const Reply second = gServer->post("/api/emergencies", emergencyBody("A", "Second emergency", "Low"));
    CHECK_EQ(second.status, 201);
    gSecondId = second.body.at("id").get<std::string>();

    const Reply third = gServer->post("/api/emergencies", emergencyBody("B", "Third emergency", "high"));
    CHECK_EQ(third.status, 201);   // priority text ignores letter case
    gThirdId = third.body.at("id").get<std::string>();

    // Queue order: High (first), High (third, FIFO), Low (second).
    CHECK_EQ(gServer->get("/api/emergencies/" + gFirstId).body.at("queuePosition").get<int>(), 1);
    CHECK_EQ(gServer->get("/api/emergencies/" + gThirdId).body.at("queuePosition").get<int>(), 2);
    CHECK_EQ(gServer->get("/api/emergencies/" + gSecondId).body.at("queuePosition").get<int>(), 3);

    const Reply next = gServer->get("/api/emergencies/next");
    CHECK_EQ(next.body.at("emergency").at("id").get<std::string>(), gFirstId);
    CHECK_EQ(next.body.at("queueLength").get<int>(), 3);

    CHECK_EQ(gServer->get("/api/emergencies").body.at("count").get<int>(), 3);
    CHECK_EQ(gServer->get("/api/emergencies?status=Pending").body.at("count").get<int>(), 3);
    CHECK_EQ(gServer->get("/api/emergencies?status=Completed").body.at("count").get<int>(), 0);
    CHECK_EQ(errorCode(gServer->get("/api/emergencies?status=bogus")), std::string("INVALID_STATUS"));
    CHECK_EQ(gServer->get("/api/emergencies/EM-9999").status, 404);
}

void recommendEndpoint() {
    const Reply recommendation = gServer->post("/api/dispatch/recommend", "{}");
    CHECK_EQ(recommendation.status, 200);
    CHECK_EQ(recommendation.body.at("emergencyId").get<std::string>(), gFirstId);
    CHECK(recommendation.body.at("recommendationFound").get<bool>());
    CHECK_EQ(recommendation.body.at("recommended").at("ambulanceId").get<std::string>(), std::string("AMB-02"));
    CHECK_EQ(recommendation.body.at("recommended").at("distanceKm").get<double>(), 1.0);
    CHECK_EQ(recommendation.body.at("recommended").at("estimatedMinutes").get<double>(), 2.0);
    CHECK_EQ(recommendation.body.at("candidates").size(), static_cast<std::size_t>(3));
    CHECK_EQ(recommendation.body.at("excluded").at(0).at("ambulanceId").get<std::string>(), std::string("AMB-04"));
    CHECK_EQ(recommendation.body.at("excluded").at(0).at("reason").get<std::string>(), std::string("UNREACHABLE"));

    CHECK_EQ(gServer->post("/api/dispatch/recommend", idBody("emergencyId", gFirstId)).status, 200);
    CHECK_EQ(gServer->post("/api/dispatch/recommend", "").status, 200);   // empty body = "the next one"

    const Reply outOfOrder = gServer->post("/api/dispatch/recommend", idBody("emergencyId", gSecondId));
    CHECK_EQ(outOfOrder.status, 409);
    CHECK_EQ(errorCode(outOfOrder), std::string("NOT_NEXT_IN_QUEUE"));
    CHECK_EQ(gServer->post("/api/dispatch/recommend", idBody("emergencyId", "EM-9999")).status, 404);
    CHECK_EQ(gServer->post("/api/dispatch/recommend", "{ nope").status, 400);
    CHECK_EQ(gServer->post("/api/dispatch/recommend", R"({"emergencyId": 5})").status, 400);

    // The recommendation is advice only: nothing changed.
    CHECK_EQ(gServer->get("/api/emergencies/" + gFirstId).body.at("status").get<std::string>(), std::string("Pending"));
}

void confirmEndpoint() {
    CHECK_EQ(gServer->post("/api/dispatch/confirm", "{ nope").status, 400);
    CHECK_EQ(gServer->post("/api/dispatch/confirm", idBody("emergencyId", gFirstId)).status, 400);   // no ambulanceId
    CHECK_EQ(errorCode(gServer->post("/api/dispatch/confirm", confirmBody(gFirstId, "AMB-99"))), std::string("AMBULANCE_NOT_FOUND"));
    CHECK_EQ(gServer->post("/api/dispatch/confirm", confirmBody(gFirstId, "AMB-99")).status, 404);
    CHECK_EQ(gServer->post("/api/dispatch/confirm", confirmBody("EM-9999", "AMB-01")).status, 404);

    const Reply unreachable = gServer->post("/api/dispatch/confirm", confirmBody(gFirstId, "AMB-04"));
    CHECK_EQ(unreachable.status, 409);
    CHECK_EQ(errorCode(unreachable), std::string("AMBULANCE_UNREACHABLE"));

    const Reply outOfOrder = gServer->post("/api/dispatch/confirm", confirmBody(gSecondId, "AMB-01"));
    CHECK_EQ(outOfOrder.status, 409);
    CHECK_EQ(errorCode(outOfOrder), std::string("NOT_NEXT_IN_QUEUE"));

    const Reply confirmed = gServer->post("/api/dispatch/confirm", confirmBody(gFirstId, "AMB-02"));
    CHECK_EQ(confirmed.status, 200);
    CHECK_EQ(confirmed.body.at("emergency").at("status").get<std::string>(), std::string("Assigned"));
    CHECK_EQ(confirmed.body.at("emergency").at("assignedAmbulanceId").get<std::string>(), std::string("AMB-02"));
    CHECK_EQ(confirmed.body.at("ambulance").at("status").get<std::string>(), std::string("Busy"));

    const Reply duplicate = gServer->post("/api/dispatch/confirm", confirmBody(gFirstId, "AMB-01"));
    CHECK_EQ(duplicate.status, 409);
    CHECK_EQ(errorCode(duplicate), std::string("INVALID_STATE"));

    const Reply busy = gServer->post("/api/dispatch/confirm", confirmBody(gThirdId, "AMB-02"));
    CHECK_EQ(busy.status, 409);
    CHECK_EQ(errorCode(busy), std::string("AMBULANCE_BUSY"));

    const Reply dashboard = gServer->get("/api/dashboard");
    CHECK_EQ(dashboard.body.at("counts").at("assigned").get<int>(), 1);
    CHECK_EQ(dashboard.body.at("counts").at("pending").get<int>(), 2);
    CHECK_EQ(dashboard.body.at("counts").at("ambulancesBusy").get<int>(), 1);

    // The busy ambulance is now excluded from the next recommendation.
    const Reply next = gServer->post("/api/dispatch/recommend", "{}");
    CHECK_EQ(next.body.at("emergencyId").get<std::string>(), gThirdId);
    bool busyListed = false;
    for (const json& item : next.body.at("excluded")) {
        if (item.at("ambulanceId").get<std::string>() == "AMB-02") {
            busyListed = item.at("reason").get<std::string>() == "BUSY";
        }
    }
    CHECK(busyListed);
}

void hospitalSelectionAndStatusTransitions() {
    const Reply options = gServer->get("/api/hospitals?emergencyId=" + gFirstId);
    CHECK_EQ(options.status, 200);
    CHECK_EQ(options.body.at("hospitals").at(0).at("id").get<std::string>(), std::string("H1"));
    CHECK_EQ(options.body.at("hospitals").at(0).at("distanceKm").get<double>(), 4.0);
    CHECK(!options.body.at("hospitals").at(2).at("reachable").get<bool>());
    CHECK_EQ(gServer->get("/api/hospitals?emergencyId=EM-9999").status, 404);

    const std::string hospitalPath = "/api/emergencies/" + gFirstId + "/hospital";
    CHECK_EQ(gServer->put(hospitalPath, "{ nope").status, 400);
    CHECK_EQ(gServer->put(hospitalPath, "{}").status, 400);
    CHECK_EQ(gServer->put(hospitalPath, idBody("hospitalId", "H99")).status, 404);
    CHECK_EQ(errorCode(gServer->put(hospitalPath, idBody("hospitalId", "H3"))), std::string("HOSPITAL_UNREACHABLE"));
    CHECK_EQ(gServer->put("/api/emergencies/EM-9999/hospital", idBody("hospitalId", "H1")).status, 404);
    CHECK_EQ(gServer->put("/api/emergencies/" + gSecondId + "/hospital", idBody("hospitalId", "H1")).status, 409);   // still Pending

    // A trip cannot start without a hospital.
    const std::string statusPath = "/api/emergencies/" + gFirstId + "/status";
    CHECK_EQ(errorCode(gServer->patch(statusPath, statusBody("EnRoute"))), std::string("HOSPITAL_REQUIRED"));

    const Reply selected = gServer->put(hospitalPath, idBody("hospitalId", "H1"));
    CHECK_EQ(selected.status, 200);
    CHECK_EQ(selected.body.at("emergency").at("hospitalId").get<std::string>(), std::string("H1"));

    // Invalid status requests.
    CHECK_EQ(gServer->patch(statusPath, "{ nope").status, 400);
    CHECK_EQ(gServer->patch(statusPath, R"({"status": 7})").status, 400);
    CHECK_EQ(errorCode(gServer->patch(statusPath, statusBody("flying"))), std::string("INVALID_STATUS"));
    CHECK_EQ(gServer->patch("/api/emergencies/EM-9999/status", statusBody("EnRoute")).status, 404);
    CHECK_EQ(errorCode(gServer->patch(statusPath, statusBody("Pending"))), std::string("INVALID_TRANSITION"));
    CHECK_EQ(gServer->patch(statusPath, statusBody("Completed")).status, 409);   // cannot skip En Route
    CHECK_EQ(gServer->patch("/api/emergencies/" + gSecondId + "/status", statusBody("EnRoute")).status, 409);   // Pending

    // Valid transitions.
    const Reply enRoute = gServer->patch(statusPath, statusBody("En Route"));
    CHECK_EQ(enRoute.status, 200);
    CHECK_EQ(enRoute.body.at("emergency").at("status").get<std::string>(), std::string("En Route"));
    CHECK_EQ(gServer->patch(statusPath, statusBody("EnRoute")).status, 409);   // repeating is refused

    const Reply completed = gServer->patch(statusPath, statusBody("Completed"));
    CHECK_EQ(completed.status, 200);
    CHECK_EQ(completed.body.at("ambulance").at("status").get<std::string>(), std::string("Available"));
    CHECK_EQ(gServer->patch(statusPath, statusBody("EnRoute")).status, 409);   // Completed is final

    const Reply routes = gServer->get("/api/routes?emergencyId=" + gFirstId);
    CHECK_EQ(routes.status, 200);
    CHECK(!routes.body.at("ambulanceRoute").is_null());
    CHECK(!routes.body.at("hospitalRoute").is_null());

    // Leave the third emergency Assigned (AMB-01), so the restart test has an active record.
    CHECK_EQ(gServer->post("/api/dispatch/confirm", confirmBody(gThirdId, "AMB-01")).status, 200);
}

void stateSurvivesARestart() {
    const Reply before = gServer->get("/api/emergencies");
    CHECK_EQ(before.body.at("count").get<int>(), 3);
    CHECK(fs::exists(gStatePath));

    gServer->stop();
    TestServer restarted;
    CHECK(restarted.start(fs::path(gStatePath).parent_path().parent_path() / "data", gStatePath));

    const Reply after = restarted.get("/api/emergencies");
    CHECK_EQ(after.body.at("count").get<int>(), 3);
    CHECK_EQ(restarted.get("/api/emergencies/" + gFirstId).body.at("status").get<std::string>(), std::string("Completed"));
    CHECK_EQ(restarted.get("/api/emergencies/" + gThirdId).body.at("status").get<std::string>(), std::string("Assigned"));

    // AMB-01 is Busy again after the restart (derived from the saved emergency).
    // Keep the reply in a variable: looping directly over a temporary reply would leave a dangling reference.
    const Reply fleetAfterRestart = restarted.get("/api/ambulances");
    bool amb01Busy = false;
    for (const json& item : fleetAfterRestart.body.at("ambulances")) {
        if (item.at("id").get<std::string>() == "AMB-01") amb01Busy = item.at("status").get<std::string>() == "Busy";
    }
    CHECK(amb01Busy);

    // The waiting queue and the sequence counter continue where they stopped.
    CHECK_EQ(restarted.get("/api/emergencies/next").body.at("emergency").at("id").get<std::string>(), gSecondId);
    const Reply fresh = restarted.post("/api/emergencies", emergencyBody("C", "After restart", "Medium"));
    CHECK_EQ(fresh.status, 201);
    CHECK_EQ(fresh.body.at("sequence").get<int>(), 4);

    // Reset needs an explicit confirmation.
    CHECK_EQ(restarted.post("/api/admin/reset", "").status, 400);
    CHECK_EQ(restarted.post("/api/admin/reset", R"({"confirm": false})").status, 400);
    CHECK_EQ(restarted.get("/api/emergencies").body.at("count").get<int>(), 4);
    CHECK_EQ(restarted.post("/api/admin/reset", R"({"confirm": true})").status, 200);
    CHECK_EQ(restarted.get("/api/emergencies").body.at("count").get<int>(), 0);
    CHECK_EQ(restarted.get("/api/dashboard").body.at("counts").at("ambulancesBusy").get<int>(), 0);
}

void startUpHandlesBadFilesGracefully() {
    const fs::path root = fs::temp_directory_path() / "resq_api_test_startup";
    fs::remove_all(root);

    // (a) Missing data files: refuse to start, with a clear message.
    {
        Application application;
        const OpResult result = application.initialize((root / "no-such-folder").string(), (root / "s.json").string());
        CHECK(!result.ok);
        CHECK(result.message.find("map.json") != std::string::npos);
    }
    // (b) Invalid data (a negative road distance): refuse to start.
    {
        std::string badMap = kMapJson;
        badMap.replace(badMap.find("\"distanceKm\":2.0"), 16, "\"distanceKm\":-2.0");
        writeDataFolder(root / "bad-data", badMap);
        Application application;
        const OpResult result = application.initialize((root / "bad-data").string(), (root / "s.json").string());
        CHECK(!result.ok);
        CHECK(result.message.find("distance") != std::string::npos);
    }
    // (c) Corrupt state file: start empty, keep the bad file as *.corrupt.
    {
        writeDataFolder(root / "data");
        writeFile(root / "state-corrupt.json", "{ this is not valid json");
        Application application;
        CHECK(application.initialize((root / "data").string(), (root / "state-corrupt.json").string()).ok);
        CHECK(application.manager().allEmergencies().empty());
        CHECK(fs::exists(root / "state-corrupt.json.corrupt"));
        CHECK(!fs::exists(root / "state-corrupt.json"));
        CHECK(!application.startupNotices().empty());
    }
    // (d) Well-formed but inconsistent state (unknown location): start empty, keep the file aside.
    {
        writeFile(root / "state-inconsistent.json",
                  R"({"schemaVersion":1,"nextSequence":2,"emergencies":[{"id":"EM-0001","sequence":1,)"
                  R"("locationId":"NOWHERE","description":"x","priority":"High","status":"Pending",)"
                  R"("assignedAmbulanceId":"","ambulanceDistanceKm":0,"ambulanceRoute":[],)"
                  R"("hospitalId":"","hospitalDistanceKm":0,"hospitalRoute":[]}]})");
        Application application;
        CHECK(application.initialize((root / "data").string(), (root / "state-inconsistent.json").string()).ok);
        CHECK(application.manager().allEmergencies().empty());
        CHECK(fs::exists(root / "state-inconsistent.json.corrupt"));
    }
    fs::remove_all(root);
}

}  // namespace

int main() {
    std::cout << "=== ResQ API integration tests ===\n";

    const fs::path root = fs::temp_directory_path() / "resq_api_test_main";
    fs::remove_all(root);
    writeDataFolder(root / "data");
    gStatePath = root / "state" / "state.json";

    TestServer server;
    if (!server.start(root / "data", gStatePath)) {
        std::cerr << "Could not start the test server.\n";
        return 1;
    }
    gServer = &server;

    RUN_TEST(staticFilesHealthAndUnknownPaths);
    RUN_TEST(readEndpointsOnAnEmptySystem);
    RUN_TEST(routesEndpoint);
    RUN_TEST(createEmergencyRejectsInvalidRequests);
    RUN_TEST(createEmergenciesAndReadThemBack);
    RUN_TEST(recommendEndpoint);
    RUN_TEST(confirmEndpoint);
    RUN_TEST(hospitalSelectionAndStatusTransitions);
    RUN_TEST(stateSurvivesARestart);
    RUN_TEST(startUpHandlesBadFilesGracefully);

    server.stop();
    fs::remove_all(root);

    const resq_test::TestCounters& result = resq_test::counters();
    std::cout << "\n" << result.testsRun << " tests, " << result.checks << " checks, "
              << result.failedChecks << " failed checks.\n";
    if (result.testsFailed == 0) {
        std::cout << "ALL API TESTS PASSED\n";
        return 0;
    }
    std::cout << result.testsFailed << " TEST(S) FAILED\n";
    return 1;
}
