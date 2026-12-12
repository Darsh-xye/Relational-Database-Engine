#pragma once
#include "Database.h"
#include <mutex>
#include <string>

// HTTP server that exposes the database over the network.
//
//   GET  /health                     -> {"status": "ok"}
//   POST /query   {"sql": "..."}     -> {"columns": [...], "types": [...], "rows": [[...]],
//                                        "message": "...", "execution_ms": 0.12}
//
// Errors return status 400 with {"error": "..."}.
//
// The engine is not thread-safe, so a mutex lets only one statement run
// at a time. Requests are still accepted in parallel; they just queue.
class Server {
private:
    Database* db;
    std::mutex dbMutex;

public:
    explicit Server(Database* db);

    // Blocks until stop() is called (e.g. on Ctrl+C or `docker stop`)
    void run(const std::string& host, int port);
    void stop();
};
