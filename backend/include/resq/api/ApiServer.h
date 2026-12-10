// ApiServer.h
// ---------------------------------------------------------------------------
// The HTTP layer. It does only four things:
//   1. check that the request is well-formed (JSON, field types, lengths),
//   2. call the matching DispatchManager method (ALL decisions and ALL
//      shortest-path calculations happen there, in C++),
//   3. save the state after every change,
//   4. translate the result into JSON and an HTTP status code.
// It contains no routing/priority logic of its own.
// ---------------------------------------------------------------------------
#ifndef RESQ_API_API_SERVER_H
#define RESQ_API_API_SERVER_H

#include <cstddef>
#include <mutex>
#include <string>

#include "httplib.h"
#include "resq/app/Application.h"

namespace resq {

struct ServerConfig {
    std::string host;          // e.g. "127.0.0.1" (this computer only)
    int port = 0;              // 0 = let the system pick a free port (used by tests)
    std::string frontendDir;   // folder with the static frontend files ("" = none)
    std::size_t maxBodyBytes = 0;  // larger request bodies are rejected (HTTP 413)
};

class ApiServer {
public:
    ApiServer(Application& application, ServerConfig config);

    // Opens the port. Returns false if it is already in use / not allowed.
    bool bind();
    // Handles requests until stop() is called. Call bind() first.
    void serve();
    void stop();
    int port() const;  // the port actually in use (after bind)

private:
    void registerRoutes();

    void handleHealth(const httplib::Request& request, httplib::Response& response);
    void handleDashboard(const httplib::Request& request, httplib::Response& response);
    void handleMap(const httplib::Request& request, httplib::Response& response);
    void handleAmbulances(const httplib::Request& request, httplib::Response& response);
    void handleHospitals(const httplib::Request& request, httplib::Response& response);
    void handleListEmergencies(const httplib::Request& request, httplib::Response& response);
    void handleCreateEmergency(const httplib::Request& request, httplib::Response& response);
    void handleNextEmergency(const httplib::Request& request, httplib::Response& response);
    void handleGetEmergency(const httplib::Request& request, httplib::Response& response);
    void handleRecommend(const httplib::Request& request, httplib::Response& response);
    void handleConfirm(const httplib::Request& request, httplib::Response& response);
    void handleSelectHospital(const httplib::Request& request, httplib::Response& response);
    void handleUpdateStatus(const httplib::Request& request, httplib::Response& response);
    void handleRoutes(const httplib::Request& request, httplib::Response& response);
    void handleReset(const httplib::Request& request, httplib::Response& response);
    void handleGetTraffic(const httplib::Request& request, httplib::Response& response);
    void handleSetTraffic(const httplib::Request& request, httplib::Response& response);
    void handleTrafficPreset(const httplib::Request& request, httplib::Response& response);
    void handleTrafficReset(const httplib::Request& request, httplib::Response& response);
    void handleTrace(const httplib::Request& request, httplib::Response& response);
    void handleSimulation(const httplib::Request& request, httplib::Response& response);
    void handlePause(const httplib::Request& request, httplib::Response& response, bool pause);
    void handleGetSettings(const httplib::Request& request, httplib::Response& response);
    void handleSetSettings(const httplib::Request& request, httplib::Response& response);

    // Saves the state after a change; on failure writes a 500 response and returns false.
    bool persistOrFail(httplib::Response& response);

    Application& app_;
    ServerConfig config_;
    httplib::Server server_;
    std::mutex mutex_;  // handlers run on several threads; one request at a time touches the data
    int boundPort_ = 0;
};

}  // namespace resq

#endif  // RESQ_API_API_SERVER_H
