#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include "include/Database.h"
#include "include/REPL.h"
#include "include/Server.h"

namespace {

Server* runningServer = nullptr;

// Ctrl+C or `docker stop` (SIGTERM): stop the server cleanly
void handleStopSignal(int) {
    if (runningServer) runningServer->stop();
}

void printUsage() {
    std::cout << "Usage:\n"
              << "  db_engine [file]                                   interactive REPL\n"
              << "  db_engine --server [--host H] [--port P] [file]    HTTP server\n"
              << "Defaults: file = minidb.db, host = 127.0.0.1, port = 5433" << std::endl;
}

} // namespace

int main(int argc, char* argv[]) {
    std::string filename = "minidb.db";
    std::string host = "127.0.0.1";
    int port = 5433;
    bool serverMode = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--server") {
            serverMode = true;
        } else if (arg == "--host" && i + 1 < argc) {
            host = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = std::atoi(argv[++i]);
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else if (!arg.empty() && arg[0] != '-') {
            filename = arg;
        } else {
            printUsage();
            return 1;
        }
    }

    try {
        Database db(filename);
        std::cout << "Opened database '" << filename << "'." << std::endl;

        if (serverMode) {
            Server server(&db);
            runningServer = &server;
            std::signal(SIGINT, handleStopSignal);
            std::signal(SIGTERM, handleStopSignal);
            server.run(host, port);
            runningServer = nullptr;
        } else {
            REPL repl(&db);
            repl.start();
        }
    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
