#include "../include/ExecutionEngine.h"
#include <stdexcept>

// --- SeqScanExecutor ---
SeqScanExecutor::SeqScanExecutor(ExecutionContext* ctx, const TableInfo* table)
    : AbstractExecutor(ctx), table(table) {}

void SeqScanExecutor::init() {
    rowsScanned = 0;
    currentPageId = table->firstPageId;
    currentRowInPage = 0;

    if (table->rowCount > 0) {
        context->storage->readPage(currentPageId, currentPage);
    }
}

bool SeqScanExecutor::next(Row* row) {
    if (rowsScanned >= table->rowCount) {
        return false; // EOF
    }

    if (currentRowInPage >= table->rowsPerPage()) {
        // Page is used up: follow the link to the table's next page
        currentPageId = currentPage.getNextPageId();
        currentRowInPage = 0;
        if (currentPageId == NO_NEXT_PAGE || !context->storage->readPage(currentPageId, currentPage)) {
            throw std::runtime_error("Table '" + table->name + "' is missing a data page.");
        }
    }

    // Deserialize the row from the current page
    uint32_t offset = currentRowInPage * table->schema.getRowSize();
    if (row) {
        row->deserialize(currentPage.rowData() + offset, table->schema);
    }

    currentRowInPage++;
    rowsScanned++;
    return true;
}

// --- InsertExecutor ---
InsertExecutor::InsertExecutor(ExecutionContext* ctx, TableInfo* table, const std::vector<Row>& rows)
    : AbstractExecutor(ctx), table(table), rowsToInsert(rows), rowsInserted(0) {}

void InsertExecutor::init() {
    rowsInserted = 0;
}

bool InsertExecutor::next(Row* row) {
    if (rowsInserted >= rowsToInsert.size()) {
        return false; // Done
    }

    const Row& newRow = rowsToInsert[rowsInserted];
    StorageManager* storage = context->storage;
    uint32_t rowsPerPage = table->rowsPerPage();
    uint32_t rowSize = table->schema.getRowSize();
    uint32_t slot = table->rowCount % rowsPerPage;

    if (table->rowCount > 0 && slot == 0) {
        // Last page is full: start a new page and link it to the old last page
        uint32_t newPageId = context->catalog->allocatePage();

        Page newPage;
        newRow.serialize(newPage.rowData(), table->schema);
        storage->writePage(newPageId, newPage);

        Page lastPage;
        storage->readPage(table->lastPageId, lastPage);
        lastPage.setNextPageId(newPageId);
        storage->writePage(table->lastPageId, lastPage);

        table->lastPageId = newPageId;
    } else {
        // Room left on the last page: write the row into the next free slot
        Page lastPage;
        storage->readPage(table->lastPageId, lastPage);
        newRow.serialize(lastPage.rowData() + slot * rowSize, table->schema);
        storage->writePage(table->lastPageId, lastPage);
    }

    // Only now record the row in the catalog
    table->rowCount++;
    context->catalog->save();

    if (table->index) {
        table->index->insert(newRow.getValues()[0].intValue, newRow);
    }

    if (row) {
        *row = newRow; // Return the inserted row
    }
    rowsInserted++;
    return true;
}

// --- FilterExecutor ---
FilterExecutor::FilterExecutor(ExecutionContext* ctx, std::unique_ptr<AbstractExecutor> child,
                               std::unique_ptr<AbstractExpression> predicate, const Schema& schema)
    : AbstractExecutor(ctx), child(std::move(child)), predicate(std::move(predicate)), schema(schema) {}

void FilterExecutor::init() {
    child->init();
}

bool FilterExecutor::next(Row* row) {
    while (child->next(row)) {
        if (predicate->evaluate(*row, schema)) {
            return true;
        }
    }
    return false; // EOF
}

// --- IndexScanExecutor ---
IndexScanExecutor::IndexScanExecutor(ExecutionContext* ctx, BPlusTree<int, Row>* tree, int key)
    : AbstractExecutor(ctx), bplusTree(tree), searchKey(key), executed(false) {}

void IndexScanExecutor::init() {
    executed = false;
}

bool IndexScanExecutor::next(Row* row) {
    if (executed) {
        return false; // Only one match expected for primary key, and we already returned it
    }

    executed = true;
    if (row != nullptr) {
        return bplusTree->search(searchKey, *row);
    }
    return false;
}
