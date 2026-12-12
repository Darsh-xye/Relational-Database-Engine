#pragma once
#include "Schema.h"
#include "StorageManager.h"
#include "BPlusTree.h"
#include "Histogram.h"
#include "Row.h"
#include <memory>
#include <string>
#include <vector>

// Limits that keep every catalog entry a fixed size on page 0
constexpr uint32_t MAX_TABLES = 10;
constexpr uint32_t MAX_COLUMNS = 8;
constexpr uint32_t MAX_NAME_LENGTH = 31;   // + 1 byte for '\0'
constexpr uint32_t MAX_VARCHAR_SIZE = 255;
constexpr size_t INDEX_ORDER = 4;          // max keys per B+ Tree node before it splits

// Everything the engine knows about one table
struct TableInfo {
    std::string name;
    Schema schema;
    uint32_t firstPageId = NO_NEXT_PAGE;
    uint32_t lastPageId = NO_NEXT_PAGE;
    uint32_t rowCount = 0;

    // In-memory B+ Tree on the first column (only if it is an INT).
    // It maps each key to the row's location on disk (RecordId).
    // It is not saved to disk: it is rebuilt from the table at startup.
    std::unique_ptr<BPlusTree<int, RecordId>> index;

    // Statistics on the key column, used by the optimizer.
    // Rebuilt from the index when the table has grown by 20% or more.
    Histogram keyHistogram;

    uint32_t rowsPerPage() const {
        return (PAGE_SIZE - DATA_PAGE_HEADER_SIZE) / schema.getRowSize();
    }
};

// The Catalog is the database's "table of contents". It lives on page 0:
//
//   [ magic "MINIDB" | version | next free page | number of tables |
//     table entry 0 | table entry 1 | ... ]
//
//   table entry = name, columns (name, type, size),
//                 first data page, last data page, row count
class Catalog {
private:
    StorageManager* storage;
    uint32_t nextFreePageId;
    std::vector<std::unique_ptr<TableInfo>> tables;

public:
    explicit Catalog(StorageManager* storage);

    // Reads page 0. A brand new file gets an empty header instead.
    void load();

    // Writes the catalog back to page 0
    void save();

    // Returns nullptr if the table does not exist
    TableInfo* getTable(const std::string& name);
    const std::vector<std::unique_ptr<TableInfo>>& getTables() const { return tables; }

    // Creates the table, gives it its first data page and saves the catalog
    TableInfo* createTable(const std::string& name, const Schema& schema);

    // Hands out the next unused page id (call save() to persist it)
    uint32_t allocatePage();
};
