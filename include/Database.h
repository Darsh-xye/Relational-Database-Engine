#pragma once
#include "StorageManager.h"
#include "Catalog.h"
#include "ExecutionEngine.h"
#include "Parser.h"
#include <string>
#include <vector>

// The optimizer's choice for reading a table, with the numbers behind it
struct AccessPlan {
    bool hasKeyRange = false;   // does the WHERE clause limit the primary key?
    long long low = 0;          // primary key range [low, high]
    long long high = 0;
    double estimatedRows = 0;   // from the histogram
    double seqScanCost = 0;     // estimated cost of a sequential scan
    double indexScanCost = 0;   // estimated cost of an index scan
    bool useIndex = false;
    bool forced = false;        // chosen by SET SCAN, not by cost
};

// The result of one SQL statement
struct QueryResult {
    std::vector<std::string> columns;          // empty for CREATE / INSERT
    std::vector<DataType> columnTypes;         // one per column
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

    // SET SCAN override, used to benchmark both plans (like PostgreSQL's
    // enable_seqscan). Applies to every later SELECT until changed.
    ScanMode scanMode = ScanMode::AUTO;

    // The B+ Trees live in memory only, so they are rebuilt at startup
    // with one sequential scan per table.
    void rebuildIndexes();

    // Rebuilds the table's histogram if it has grown by 20% or more
    void refreshStatistics(TableInfo* table);

    QueryResult executeCreateTable(const CreateTableStatement& stmt);
    QueryResult executeInsert(const InsertStatement& stmt);
    QueryResult executeSelect(const SelectStatement& stmt);
    QueryResult executeShowTables();
    QueryResult executeDescribe(const std::string& tableName);

    // Cost-based optimizer: picks IndexScan or SeqScan for a SELECT
    AccessPlan chooseAccessPlan(TableInfo* table, const std::vector<Condition>& where);

public:
    explicit Database(const std::string& filename);

    // Runs one SQL statement. Throws std::runtime_error on any error.
    QueryResult execute(const std::string& sql);
};
