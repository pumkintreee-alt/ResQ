// test_api_traffic.cpp - integration tests for the traffic-aware dispatch API:
// pickup-area rule, traffic endpoints, recommendation with a real Dijkstra trace,
// settings, automatic trip completion and persistence of traffic.
// Real HTTP requests against the real server, with its own small synthetic map:
//
//   A(base) --2-- P1 --3-- B(base)        P1 --1-- H(hospital)
//                  |                      P1 --4-- P2      B --2-- P2
//   Speed 60 km/h, so 1 km = 1 minute.   roads: 0 A-P1, 1 B-P1, 2 P1-H, 3 P1-P2, 4 B-P2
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

using namespace resq;
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

const char* const kMapJson = R"({
  "schemaVersion": 1,
  "simulation": { "assumedAverageSpeedKmh": 60.0 },
  "locations": [
    {"id":"A","name":"Base A","type":"AmbulanceBase","verified":true},
    {"id":"B","name":"Base B","type":"AmbulanceBase","verified":true},
    {"id":"P1","name":"Pickup 1","type":"PickupArea","verified":true},
    {"id":"P2","name":"Pickup 2","type":"PickupArea","verified":true},
    {"id":"H","name":"Hospital","type":"Hospital","verified":true}
  ],
  "roads": [
    {"from":"A","to":"P1","distanceKm":2.0,"verified":true},
    {"from":"B","to":"P1","distanceKm":3.0,"verified":true},
    {"from":"P1","to":"H","distanceKm":1.0,"verified":true},
    {"from":"P1","to":"P2","distanceKm":4.0,"verified":true},
    {"from":"B","to":"P2","distanceKm":2.0,"verified":true}
  ]
})";
const char* const kHospitalsJson = R"({"hospitals":[{"id":"H1","name":"Hospital 1","locationId":"H"}]})";
const char* const kAmbulancesJson = R"({"ambulances":[
  {"id":"AMB-01","baseLocationId":"A"}, {"id":"AMB-02","baseLocationId":"B"}]})";

void writeFile(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

struct Reply {
    int status = 0;
    json body;
};

Reply toReply(const httplib::Result& result) {
    Reply reply;
    if (result) {
        reply.status = result->status;
        reply.body = json::parse(result->body, nullptr, false);
    }
    return reply;
}

class TestServer {
public:
    ~TestServer() { stop(); }
    bool start(const fs::path& dataDir, const fs::path& statePath) {
        if (!application_.initialize(dataDir.string(), statePath.string()).ok) return false;
        ServerConfig config;
        config.host = "127.0.0.1";
        config.port = 0;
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
    Reply post(const std::string& path, const std::string& body) { return toReply(client_->Post(path, body, "application/json")); }
    Reply put(const std::string& path, const std::string& body) { return toReply(client_->Put(path, body, "application/json")); }
    Reply patch(const std::string& path, const std::string& body) { return toReply(client_->Patch(path, body, "application/json")); }

private:
    Application application_;
    std::unique_ptr<ApiServer> server_;
    std::unique_ptr<httplib::Client> client_;
    std::thread thread_;
};

TestServer* gServer = nullptr;
fs::path gRoot;

std::string errorCode(const Reply& reply) {
    return reply.body.contains("error") ? reply.body.at("error").at("code").get<std::string>() : "";
}
std::string traffic(int roadId, const std::string& level) {
    return json{{"roadId", roadId}, {"level", level}}.dump();
}
std::string newEmergency(const std::string& location) {
    return json{{"locationId", location}, {"description", "test"}, {"priority", "High"}}.dump();
}

void resetEverything() {
    CHECK_EQ(gServer->post("/api/admin/reset", R"({"confirm":true})").status, 200);
}

// ---------------------------------------------------------------------------
void hospitalsAndBasesAreNotPickupAreas() {
    resetEverything();
    CHECK_EQ(errorCode(gServer->post("/api/emergencies", newEmergency("H"))), std::string("INVALID_PICKUP_LOCATION"));
    CHECK_EQ(errorCode(gServer->post("/api/emergencies", newEmergency("A"))), std::string("INVALID_PICKUP_LOCATION"));
    CHECK_EQ(gServer->post("/api/emergencies", newEmergency("P1")).status, 201);
}

void trafficEndpointsValidateAndUpdate() {
    resetEverything();
    Reply list = gServer->get("/api/traffic");
    CHECK_EQ(list.status, 200);
    CHECK_EQ(list.body.at("roads").size(), static_cast<std::size_t>(5));
    CHECK_EQ(list.body.at("roads")[0].at("level").get<std::string>(), std::string("Clear"));
    CHECK(list.body.at("notice").get<std::string>().find("SIMULATED") != std::string::npos);

    Reply changed = gServer->put("/api/traffic", traffic(0, "Heavy"));
    CHECK_EQ(changed.status, 200);
    CHECK_EQ(changed.body.at("road").at("level").get<std::string>(), std::string("Heavy"));
    CHECK_EQ(changed.body.at("summary").at("heavy").get<int>(), 1);
    CHECK_EQ(gServer->put("/api/traffic", json{{"from", "B"}, {"to", "P2"}, {"level", "moderate"}}.dump()).status, 200);

    CHECK_EQ(errorCode(gServer->put("/api/traffic", traffic(0, "jammed"))), std::string("INVALID_TRAFFIC_LEVEL"));
    CHECK_EQ(errorCode(gServer->put("/api/traffic", traffic(99, "Heavy"))), std::string("ROAD_NOT_FOUND"));
    CHECK_EQ(gServer->put("/api/traffic", traffic(99, "Heavy")).status, 404);
    CHECK_EQ(errorCode(gServer->put("/api/traffic", traffic(-1, "Heavy"))), std::string("ROAD_NOT_FOUND"));
    CHECK_EQ(errorCode(gServer->put("/api/traffic", json{{"roadId", "x"}, {"level", "Heavy"}}.dump())), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->put("/api/traffic", json{{"roadId", 1}, {"from", "A"}, {"level", "Heavy"}}.dump())), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->put("/api/traffic", json{{"level", "Heavy"}}.dump())), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->put("/api/traffic", json{{"from", "A"}, {"to", "H"}, {"level", "Heavy"}}.dump())), std::string("ROAD_NOT_FOUND"));
    CHECK_EQ(errorCode(gServer->put("/api/traffic", R"({"roadId":0})")), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->put("/api/traffic", "not json")), std::string("MALFORMED_JSON"));

    CHECK_EQ(errorCode(gServer->post("/api/traffic/preset", R"({"preset":"gridlock"})")), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->post("/api/traffic/preset", "{}")), std::string("INVALID_FIELD"));
    Reply preset = gServer->post("/api/traffic/preset", R"({"preset":"rush_hour"})");
    CHECK_EQ(preset.status, 200);
    CHECK(preset.body.at("summary").at("heavy").get<int>() >= 1);
    CHECK_EQ(gServer->post("/api/traffic/reset", "").status, 200);
    CHECK_EQ(gServer->get("/api/traffic").body.at("summary").at("clear").get<int>(), 5);
}

void recommendationFollowsTrafficAndReturnsARealTrace() {
    resetEverything();
    CHECK_EQ(gServer->post("/api/emergencies", newEmergency("P1")).status, 201);

    Reply rec = gServer->post("/api/dispatch/recommend", "{}");
    CHECK_EQ(rec.status, 200);
    CHECK_EQ(rec.body.at("recommended").at("ambulanceId").get<std::string>(), std::string("AMB-01"));
    CHECK_EQ(rec.body.at("recommended").at("estimatedMinutes").get<double>(), 2.0);   // 2 km at 60 km/h
    CHECK(!rec.body.at("trafficChangedWinner").get<bool>());
    const json& trace = rec.body.at("trace");
    CHECK_EQ(trace.at("events")[0].at("type").get<std::string>(), std::string("start"));
    CHECK_EQ(trace.at("events")[0].at("vertex").get<std::string>(), std::string("A"));
    CHECK_EQ(trace.at("target").get<std::string>(), std::string("P1"));
    CHECK_EQ(trace.at("events").back().at("type").get<std::string>(), std::string("finish"));

    // Heavy traffic on A-P1 (2 km * 2.5 = 5 > 3): AMB-02 now wins although AMB-01 is closer.
    CHECK_EQ(gServer->put("/api/traffic", traffic(0, "Heavy")).status, 200);
    rec = gServer->post("/api/dispatch/recommend", "{}");
    CHECK_EQ(rec.body.at("recommended").at("ambulanceId").get<std::string>(), std::string("AMB-02"));
    CHECK(rec.body.at("trafficChangedWinner").get<bool>());
    CHECK_EQ(rec.body.at("closestByDistanceId").get<std::string>(), std::string("AMB-01"));
    CHECK(rec.body.at("explanation").get<std::string>().find("AMB-01") != std::string::npos);
    CHECK_EQ(rec.body.at("candidates").size(), static_cast<std::size_t>(2));
    CHECK_EQ(rec.body.at("recommended").at("worstTraffic").get<std::string>(), std::string("Clear"));
    CHECK_EQ(rec.body.at("trace").at("events")[0].at("vertex").get<std::string>(), std::string("B"));

    // Block A-P1: AMB-01 can not leave its base.
    CHECK_EQ(gServer->put("/api/traffic", traffic(0, "Blocked")).status, 200);
    rec = gServer->post("/api/dispatch/recommend", "{}");
    CHECK_EQ(rec.body.at("excluded")[0].at("ambulanceId").get<std::string>(), std::string("AMB-01"));
    CHECK_EQ(rec.body.at("excluded")[0].at("reason").get<std::string>(), std::string("BLOCKED_BY_TRAFFIC"));

    // Confirming the blocked ambulance is refused with a clear conflict.
    Reply refused = gServer->post("/api/dispatch/confirm", json{{"emergencyId", "EM-0001"}, {"ambulanceId", "AMB-01"}}.dump());
    CHECK_EQ(refused.status, 409);
    CHECK_EQ(errorCode(refused), std::string("AMBULANCE_UNREACHABLE"));

    // Block B-P1 too: AMB-02 takes the detour B-P2-P1 (2 + 4 = 6 km).
    CHECK_EQ(gServer->put("/api/traffic", traffic(1, "Blocked")).status, 200);
    rec = gServer->post("/api/dispatch/recommend", "{}");
    CHECK(rec.body.at("recommendationFound").get<bool>());
    CHECK_EQ(rec.body.at("recommended").at("distanceKm").get<double>(), 6.0);
    CHECK_EQ(rec.body.at("recommended").at("route").size(), static_cast<std::size_t>(3));

    // Block the detour as well: nobody can reach the pickup.
    CHECK_EQ(gServer->put("/api/traffic", traffic(3, "Blocked")).status, 200);
    rec = gServer->post("/api/dispatch/recommend", "{}");
    CHECK_EQ(rec.status, 200);
    CHECK(!rec.body.at("recommendationFound").get<bool>());
    CHECK(rec.body.at("recommended").is_null());
    CHECK(rec.body.at("trace").is_null());

    // Recalculation after "reset traffic": AMB-01 is the best again.
    CHECK_EQ(gServer->post("/api/traffic/reset", "").status, 200);
    rec = gServer->post("/api/dispatch/recommend", "{}");
    CHECK_EQ(rec.body.at("recommended").at("ambulanceId").get<std::string>(), std::string("AMB-01"));
}

void traceEndpointWorksAndValidates() {
    resetEverything();
    Reply trace = gServer->get("/api/dijkstra/trace?from=A&to=H");
    CHECK_EQ(trace.status, 200);
    CHECK(trace.body.at("reachable").get<bool>());
    CHECK_EQ(trace.body.at("distanceKm").get<double>(), 3.0);
    CHECK_EQ(trace.body.at("route").size(), static_cast<std::size_t>(3));
    CHECK(trace.body.at("trace").at("eventCount").get<int>() > 4);
    bool sawRelax = false;
    for (const json& event : trace.body.at("trace").at("events")) {
        if (event.at("type").get<std::string>() == "relax") sawRelax = true;
    }
    CHECK(sawRelax);

    CHECK_EQ(gServer->put("/api/traffic", traffic(2, "Blocked")).status, 200);   // P1-H blocked: H cut off
    trace = gServer->get("/api/dijkstra/trace?from=A&to=H");
    CHECK_EQ(trace.status, 200);
    CHECK(!trace.body.at("reachable").get<bool>());
    CHECK(trace.body.at("distanceKm").is_null());

    CHECK_EQ(gServer->get("/api/dijkstra/trace?from=A").status, 400);
    CHECK_EQ(errorCode(gServer->get("/api/dijkstra/trace?from=A&to=NOPE")), std::string("UNKNOWN_LOCATION"));
    CHECK_EQ(gServer->get("/api/dijkstra/trace").status, 400);
}

void settingsAreValidated() {
    Reply settings = gServer->get("/api/settings");
    CHECK_EQ(settings.status, 200);
    CHECK(settings.body.at("timeScale").get<double>() > 0.0);
    CHECK_EQ(gServer->put("/api/settings", R"({"timeScale":30})").status, 200);
    CHECK_EQ(gServer->get("/api/settings").body.at("timeScale").get<double>(), 30.0);
    CHECK_EQ(errorCode(gServer->put("/api/settings", R"({"timeScale":0})")), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->put("/api/settings", R"({"timeScale":"fast"})")), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->put("/api/settings", R"({"timeScale":99999})")), std::string("INVALID_FIELD"));
    CHECK_EQ(errorCode(gServer->put("/api/settings", "{}")), std::string("INVALID_FIELD"));
    CHECK_EQ(gServer->get("/api/settings").body.at("timeScale").get<double>(), 30.0);
}

void tripsCompleteAutomaticallyAndSurviveRestart() {
    resetEverything();
    CHECK_EQ(gServer->put("/api/settings", R"({"timeScale":600})").status, 200);   // 1 s = 10 min
    CHECK_EQ(gServer->post("/api/emergencies", newEmergency("P1")).status, 201);
    CHECK_EQ(gServer->post("/api/dispatch/confirm", json{{"emergencyId", "EM-0001"}, {"ambulanceId", "AMB-01"}}.dump()).status, 200);
    Reply assigned = gServer->get("/api/emergencies/EM-0001");
    CHECK(assigned.body.at("dispatchedAt").is_number());
    CHECK_EQ(assigned.body.at("ambulanceRoute").at("estimatedMinutes").get<double>(), 2.0);
    CHECK_EQ(assigned.body.at("trip").at("phase").get<std::string>(), std::string("NotStarted"));
    CHECK_EQ(gServer->put("/api/emergencies/EM-0001/hospital", R"({"hospitalId":"H1"})").status, 200);
    Reply started = gServer->patch("/api/emergencies/EM-0001/status", R"({"status":"EnRoute"})");
    CHECK_EQ(started.status, 200);
    CHECK(started.body.at("emergency").at("tripStartedAt").is_number());

    // total simulated trip = 2 + 1 = 3 minutes = 0.3 real seconds at scale 600
    std::this_thread::sleep_for(std::chrono::milliseconds(900));
    Reply done = gServer->get("/api/emergencies/EM-0001");
    CHECK_EQ(done.body.at("status").get<std::string>(), std::string("Completed"));
    CHECK_EQ(done.body.at("trip").at("percent").get<double>(), 100.0);
    CHECK(done.body.at("completedAt").is_number());
    Reply ambulances = gServer->get("/api/ambulances");
    CHECK_EQ(ambulances.body.at("ambulances")[0].at("status").get<std::string>(), std::string("Available"));
    CHECK_EQ(gServer->get("/api/dashboard").body.at("counts").at("completed").get<int>(), 1);

    // the auto-completion was saved to disk
    std::ifstream file(gRoot / "state" / "state.json");
    const json saved = json::parse(file, nullptr, false);
    CHECK(!saved.is_discarded());
    CHECK_EQ(saved.at("emergencies")[0].at("status").get<std::string>(), std::string("Completed"));
    CHECK_EQ(saved.at("timeScale").get<double>(), 600.0);
}

void trafficSurvivesARestartAndResetClearsIt() {
    resetEverything();
    CHECK_EQ(gServer->put("/api/traffic", traffic(1, "Heavy")).status, 200);
    CHECK_EQ(gServer->put("/api/traffic", traffic(4, "Blocked")).status, 200);
    CHECK_EQ(gServer->put("/api/settings", R"({"timeScale":25})").status, 200);
    gServer->stop();

    TestServer second;
    CHECK(second.start(gRoot / "data", gRoot / "state" / "state.json"));
    Reply restored = second.get("/api/traffic");
    CHECK_EQ(restored.body.at("roads")[1].at("level").get<std::string>(), std::string("Heavy"));
    CHECK_EQ(restored.body.at("roads")[4].at("level").get<std::string>(), std::string("Blocked"));
    CHECK_EQ(restored.body.at("roads")[0].at("level").get<std::string>(), std::string("Clear"));
    CHECK_EQ(second.get("/api/settings").body.at("timeScale").get<double>(), 25.0);
    CHECK_EQ(second.get("/api/dashboard").body.at("counts").at("roadsBlocked").get<int>(), 1);

    CHECK_EQ(second.post("/api/admin/reset", R"({"confirm":true})").status, 200);
    CHECK_EQ(second.get("/api/traffic").body.at("summary").at("clear").get<int>(), 5);
    second.stop();
}

void oldVersion1StateFilesStillLoad() {
    const fs::path state = gRoot / "state-v1.json";
    writeFile(state, R"({"schemaVersion":1,"nextSequence":2,"emergencies":[{"id":"EM-0001","sequence":1,)"
                     R"("locationId":"P1","description":"old","priority":"High","status":"Pending",)"
                     R"("assignedAmbulanceId":"","ambulanceDistanceKm":0,"ambulanceRoute":[],)"
                     R"("hospitalId":"","hospitalDistanceKm":0,"hospitalRoute":[]}]})");
    TestServer old;
    CHECK(old.start(gRoot / "data", state));
    Reply list = old.get("/api/emergencies");
    CHECK_EQ(list.body.at("count").get<int>(), 1);
    CHECK_EQ(old.get("/api/traffic").body.at("summary").at("clear").get<int>(), 5);
    old.stop();
}

void simulationClockPauseResumeAndPositionOverHttp() {
    resetEverything();
    CHECK_EQ(gServer->put("/api/settings", R"({"timeScale":30})").status, 200);   // 1 s = 0.5 simulated minutes
    Reply idle = gServer->get("/api/simulation");
    CHECK_EQ(idle.status, 200);
    CHECK(!idle.body.at("paused").get<bool>());
    CHECK_EQ(idle.body.at("trips").size(), static_cast<std::size_t>(0));

    CHECK_EQ(gServer->post("/api/emergencies", newEmergency("P1")).status, 201);
    CHECK_EQ(gServer->post("/api/dispatch/confirm", json{{"emergencyId", "EM-0001"}, {"ambulanceId", "AMB-01"}}.dump()).status, 200);
    Reply assigned = gServer->get("/api/simulation");
    CHECK_EQ(assigned.body.at("trips").size(), static_cast<std::size_t>(1));
    const json& waiting = assigned.body.at("trips")[0].at("trip");
    CHECK_EQ(waiting.at("phase").get<std::string>(), std::string("NotStarted"));
    CHECK_EQ(waiting.at("position").at("atLocation").at("id").get<std::string>(), std::string("A"));   // still at its base
    CHECK_EQ(gServer->put("/api/emergencies/EM-0001/hospital", R"({"hospitalId":"H1"})").status, 200);
    CHECK_EQ(gServer->patch("/api/emergencies/EM-0001/status", R"({"status":"EnRoute"})").status, 200);

    std::this_thread::sleep_for(std::chrono::milliseconds(1300));
    Reply moving = gServer->get("/api/simulation");
    const json& trip = moving.body.at("trips")[0].at("trip");
    CHECK_EQ(trip.at("phase").get<std::string>(), std::string("ToIncident"));
    CHECK_EQ(trip.at("position").at("leg").get<std::string>(), std::string("ambulance"));
    CHECK(trip.at("position").at("fraction").get<double>() > 0.0);
    CHECK_EQ(trip.at("position").at("to").at("id").get<std::string>(), std::string("P1"));
    CHECK(trip.at("elapsedMinutes").get<double>() > 0.0);

    // Pause: the position stops at once and does not change while paused.
    Reply paused = gServer->post("/api/simulation/pause", "");
    CHECK_EQ(paused.status, 200);
    CHECK(paused.body.at("paused").get<bool>());
    const double frozen = paused.body.at("trips")[0].at("trip").at("elapsedMinutes").get<double>();
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    Reply still = gServer->get("/api/simulation");
    CHECK_EQ(still.body.at("trips")[0].at("trip").at("elapsedMinutes").get<double>(), frozen);
    CHECK(still.body.at("trips")[0].at("trip").at("paused").get<bool>());
    CHECK(gServer->get("/api/emergencies/EM-0001").body.at("trip").at("paused").get<bool>());
    CHECK_EQ(gServer->post("/api/simulation/pause", "").status, 200);   // pausing twice is harmless

    // Changing the speed while paused keeps the position; resume continues from it.
    CHECK_EQ(gServer->put("/api/settings", R"({"timeScale":60})").status, 200);
    CHECK_EQ(gServer->get("/api/simulation").body.at("trips")[0].at("trip").at("elapsedMinutes").get<double>(), frozen);
    Reply resumed = gServer->post("/api/simulation/resume", "");
    CHECK(!resumed.body.at("paused").get<bool>());
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    CHECK(gServer->get("/api/simulation").body.at("trips")[0].at("trip").at("elapsedMinutes").get<double>() > frozen);

    // The pause state is saved in the state file.
    CHECK_EQ(gServer->post("/api/simulation/pause", "").status, 200);
    std::ifstream file(gRoot / "state" / "state.json");
    const json saved = json::parse(file, nullptr, false);
    CHECK(!saved.is_discarded());
    CHECK(saved.at("paused").get<bool>());
    CHECK(saved.at("emergencies")[0].contains("tripStartSimMinutes"));
    CHECK(!saved.at("emergencies")[0].at("ambulanceLegMinutes").empty());

    // Reset puts everything back: no trips, clock running again.
    resetEverything();
    Reply fresh = gServer->get("/api/simulation");
    CHECK(!fresh.body.at("paused").get<bool>());
    CHECK_EQ(fresh.body.at("trips").size(), static_cast<std::size_t>(0));
    CHECK_EQ(gServer->get("/api/ambulances").body.at("ambulances")[0].at("status").get<std::string>(), std::string("Available"));
    CHECK_EQ(gServer->put("/api/settings", R"({"timeScale":10})").status, 200);
}

}  // namespace

int main() {
    std::cout << "=== ResQ traffic API integration tests ===\n";
    gRoot = fs::temp_directory_path() / "resq_api_traffic_test";
    fs::remove_all(gRoot);
    writeFile(gRoot / "data" / "map.json", kMapJson);
    writeFile(gRoot / "data" / "hospitals.json", kHospitalsJson);
    writeFile(gRoot / "data" / "ambulances.json", kAmbulancesJson);

    TestServer server;
    if (!server.start(gRoot / "data", gRoot / "state" / "state.json")) {
        std::cerr << "Could not start the test server.\n";
        return 1;
    }
    gServer = &server;

    RUN_TEST(hospitalsAndBasesAreNotPickupAreas);
    RUN_TEST(trafficEndpointsValidateAndUpdate);
    RUN_TEST(recommendationFollowsTrafficAndReturnsARealTrace);
    RUN_TEST(traceEndpointWorksAndValidates);
    RUN_TEST(settingsAreValidated);
    RUN_TEST(tripsCompleteAutomaticallyAndSurviveRestart);
    // (this one must run BEFORE the restart test below, which stops the shared server)
    RUN_TEST(simulationClockPauseResumeAndPositionOverHttp);
    RUN_TEST(trafficSurvivesARestartAndResetClearsIt);
    RUN_TEST(oldVersion1StateFilesStillLoad);

    server.stop();
    fs::remove_all(gRoot);
    const resq_test::TestCounters& result = resq_test::counters();
    std::cout << "\n" << result.testsRun << " tests, " << result.checks << " checks, "
              << result.failedChecks << " failed checks.\n";
    if (result.testsFailed == 0) {
        std::cout << "ALL TRAFFIC API TESTS PASSED\n";
        return 0;
    }
    std::cout << result.testsFailed << " TEST(S) FAILED\n";
    return 1;
}
