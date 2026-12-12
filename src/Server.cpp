#include "../include/Server.h"
#include <httplib/httplib.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <iostream>

using json = nlohmann::json;

namespace {

httplib::Server httpServer;

json toJson(const QueryResult& result) {
    json rows = json::array();
    for (const auto& row : result.rows) {
        json jsonRow = json::array();
        for (const auto& value : row) {
            if (value.type == DataType::INT) jsonRow.push_back(value.intValue);
            else jsonRow.push_back(value.stringValue);
        }
        rows.push_back(jsonRow);
    }
    json types = json::array();
    for (DataType type : result.columnTypes) {
        types.push_back(type == DataType::INT ? "INT" : "VARCHAR");
    }
    return {{"columns", result.columns}, {"types", types}, {"rows", rows}, {"message", result.message}};
}

void sendJson(httplib::Response& res, int status, const json& body) {
    res.status = status;
    res.set_content(body.dump(), "application/json");
}

} // namespace

Server::Server(Database* db) : db(db) {}

void Server::run(const std::string& host, int port) {
    httpServer.Get("/health", [](const httplib::Request&, httplib::Response& res) {
        sendJson(res, 200, {{"status", "ok"}});
    });

    httpServer.Post("/query", [this](const httplib::Request& req, httplib::Response& res) {
        json body = json::parse(req.body, nullptr, /*allow_exceptions=*/false);
        if (body.is_discarded() || !body.is_object() || !body.contains("sql") || !body["sql"].is_string()) {
            sendJson(res, 400, {{"error", "Request body must be JSON like {\"sql\": \"SELECT ...\"}"}});
            return;
        }

        try {
            std::lock_guard<std::mutex> lock(dbMutex); // one statement at a time

            // Time only the engine (parse, plan, execute), not HTTP or JSON
            auto start = std::chrono::steady_clock::now();
            QueryResult result = db->execute(body["sql"].get<std::string>());
            std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;

            json response = toJson(result);
            response["execution_ms"] = elapsed.count();
            sendJson(res, 200, response);
        } catch (const std::exception& e) {
            sendJson(res, 400, {{"error", e.what()}});
        }
    });

    // Only SO_REUSEADDR (quick restarts). The library's default also sets
    // SO_REUSEPORT, which would let a second server bind the same port.
    httpServer.set_socket_options([](socket_t sock) {
        int yes = 1;
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
    });

    // One log line per request, visible in `docker logs`
    httpServer.set_logger([](const httplib::Request& req, const httplib::Response& res) {
        std::cout << req.method << " " << req.path << " " << res.status << std::endl;
    });

    std::cout << "MiniDB server listening on http://" << host << ":" << port << std::endl;
    if (!httpServer.listen(host, port)) {
        throw std::runtime_error("Could not listen on " + host + ":" + std::to_string(port) +
                                 " (is the port already in use?)");
    }
    std::cout << "Server stopped." << std::endl;
}

void Server::stop() {
    httpServer.stop();
}
