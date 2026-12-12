#pragma once
#include "StorageManager.h"
#include "Catalog.h"
#include "ExecutionEngine.h"
#include "Parser.h"
#include <string>
#include <vector>

// The result of one SQL statement
struct QueryResult {
    std::vector<std::string> columns;          // empty for CREATE / INSERT
    std::vector<std::vector<DBValue>> rows;
    std::string message;                       // e.g. "Inserted 2 rows."
};

// Database ties the pieces together:
//   SQL text -> Parser -> Statement -> executors -> QueryResult
// The REPL (and later the HTTP server) only talk to this class.
class Database {
private:
    StorageManager storage;
    Catalog catalog;
    ExecutionContext context;

    // The B+ Trees live in memory only, so they are rebuilt at startup
    // with one sequential scan per table.
    void rebuildIndexes();

    QueryResult executeCreateTable(const CreateTableStatement& stmt);
    QueryResult executeInsert(const InsertStatement& stmt);
    QueryResult executeSelect(const SelectStatement& stmt);

public:
    explicit Database(const std::string& filename);

    // Runs one SQL statement. Throws std::runtime_error on any error.
    QueryResult execute(const std::string& sql);
};
