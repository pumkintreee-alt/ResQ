// main.cpp - starts the ResQ backend.
//
//   resq_server [--host H] [--port N] [--data DIR] [--state FILE] [--frontend DIR]
//
// Every setting has a named default below and can be changed on the command line.
#include <cerrno>
#include <cstdlib>
#include <iostream>
#include <string>

#include "resq/api/ApiServer.h"
#include "resq/app/Application.h"

namespace {

// Defaults (all can be overridden on the command line).
const char* const kDefaultHost = "127.0.0.1";   // this computer only: not reachable from the network
const int kDefaultPort = 8080;
const char* const kDefaultDataDir = "data";
const char* const kDefaultStatePath = "state/state.json";
const char* const kDefaultFrontendDir = "frontend";
const std::size_t kDefaultMaxBodyBytes = 16 * 1024;  // requests larger than this get HTTP 413

struct Options {
    std::string host = kDefaultHost;
    int port = kDefaultPort;
    std::string dataDir = kDefaultDataDir;
    std::string statePath = kDefaultStatePath;
    std::string frontendDir = kDefaultFrontendDir;
    bool showHelp = false;
};

void printUsage() {
    std::cout << "ResQ backend (educational simulation, not a real emergency service)\n\n"
              << "Usage: resq_server [options]\n"
              << "  --host <address>    address to listen on     (default " << kDefaultHost << ")\n"
              << "  --port <1-65535>    port to listen on        (default " << kDefaultPort << ")\n"
              << "  --data <folder>     folder with map.json, hospitals.json, ambulances.json (default "
              << kDefaultDataDir << ")\n"
              << "  --state <file>      file where emergencies are saved (default " << kDefaultStatePath << ")\n"
              << "  --frontend <folder> folder with the static frontend (default " << kDefaultFrontendDir << ")\n"
              << "  --help              show this text\n";
}

bool parsePort(const std::string& text, int& port) {
    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0' || value < 1 || value > 65535) {
        return false;
    }
    port = static_cast<int>(value);
    return true;
}

// Returns false (with an explanation) for unknown options or missing values.
bool parseArguments(int argc, char** argv, Options& options, std::string& error) {
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--help" || argument == "-h") {
            options.showHelp = true;
            continue;
        }
        const bool knownOption = argument == "--host" || argument == "--port" || argument == "--data" ||
                                 argument == "--state" || argument == "--frontend";
        if (!knownOption) {
            error = "Unknown option '" + argument + "'.";
            return false;
        }
        if (i + 1 >= argc) {
            error = "Option '" + argument + "' needs a value.";
            return false;
        }
        const std::string value = argv[++i];
        if (argument == "--host") options.host = value;
        else if (argument == "--data") options.dataDir = value;
        else if (argument == "--state") options.statePath = value;
        else if (argument == "--frontend") options.frontendDir = value;
        else if (!parsePort(value, options.port)) {
            error = "The port must be a whole number from 1 to 65535.";
            return false;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    std::string error;
    if (!parseArguments(argc, argv, options, error)) {
        std::cerr << "Error: " << error << "\n\n";
        printUsage();
        return 2;
    }
    if (options.showHelp) {
        printUsage();
        return 0;
    }

    resq::Application application;
    const resq::OpResult started = application.initialize(options.dataDir, options.statePath);
    if (!started.ok) {
        std::cerr << "Cannot start ResQ: " << started.message << "\n";
        return 1;
    }
    for (const std::string& notice : application.startupNotices()) {
        std::cout << notice << "\n";
    }

    resq::ServerConfig config;
    config.host = options.host;
    config.port = options.port;
    config.frontendDir = options.frontendDir;
    config.maxBodyBytes = kDefaultMaxBodyBytes;

    resq::ApiServer server(application, config);
    if (!server.bind()) {
        std::cerr << "Cannot listen on " << options.host << ":" << options.port
                  << ". The port may already be in use; try --port <another number>.\n";
        return 1;
    }

    std::cout << "ResQ backend running at http://" << options.host << ":" << server.port() << "/\n"
              << "Press Ctrl+C to stop. Changes are saved to '" << options.statePath
              << "' after every request, so nothing is lost on exit.\n";
    server.serve();
    return 0;
}
