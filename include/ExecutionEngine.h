#pragma once
#include "Row.h"
#include "Schema.h"
#include "StorageManager.h"
#include "Catalog.h"
#include "Expression.h"
#include "BPlusTree.h"
#include <vector>
#include <memory>

struct ExecutionContext {
    StorageManager* storage;
    Catalog* catalog;
};

class AbstractExecutor {
protected:
    ExecutionContext* context;

public:
    AbstractExecutor(ExecutionContext* ctx) : context(ctx) {}
    virtual ~AbstractExecutor() = default;

    virtual void init() = 0;
    // Returns true if a row was found/processed, false if EOF
    virtual bool next(Row* row) = 0;
};

// SeqScanExecutor
// Reads every row of a table by following its linked list of data pages.
class SeqScanExecutor : public AbstractExecutor {
private:
    const TableInfo* table;

    uint32_t rowsScanned;
    uint32_t currentPageId;
    uint32_t currentRowInPage;
    Page currentPage;

public:
    SeqScanExecutor(ExecutionContext* ctx, const TableInfo* table);

    void init() override;
    bool next(Row* row) override;
};

// InsertExecutor
// Appends rows to the end of a table, one row per next() call.
// Write order for each row: data page(s) first, catalog (page 0) last.
// If the program stops in between, the new row is simply not counted;
// existing rows are never overwritten.
class InsertExecutor : public AbstractExecutor {
private:
    TableInfo* table;
    std::vector<Row> rowsToInsert;
    size_t rowsInserted;

public:
    InsertExecutor(ExecutionContext* ctx, TableInfo* table, const std::vector<Row>& rows);

    void init() override;
    bool next(Row* row) override;
};

// FilterExecutor
// Wraps a child executor and filters its output using an Expression.
class FilterExecutor : public AbstractExecutor {
private:
    std::unique_ptr<AbstractExecutor> child;
    std::unique_ptr<AbstractExpression> predicate;
    Schema schema;

public:
    FilterExecutor(ExecutionContext* ctx, std::unique_ptr<AbstractExecutor> child,
                   std::unique_ptr<AbstractExpression> predicate, const Schema& schema);

    void init() override;
    bool next(Row* row) override;
};

// IndexScanExecutor
// Uses a B+ tree to find a row by its integer primary key.
class IndexScanExecutor : public AbstractExecutor {
private:
    BPlusTree<int, Row>* bplusTree;
    int searchKey;
    bool executed; // Ensures we only return the row once

public:
    IndexScanExecutor(ExecutionContext* ctx, BPlusTree<int, Row>* tree, int key);

    void init() override;
    bool next(Row* row) override;
};
