#include "../include/ExecutionEngine.h"
#include <algorithm>
#include <limits>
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

RecordId SeqScanExecutor::lastRecordId() const {
    RecordId rid;
    rid.pageId = currentPageId;
    rid.slot = currentRowInPage - 1;
    return rid;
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
    RecordId rid;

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
        rid.pageId = newPageId;
        rid.slot = 0;
    } else {
        // Room left on the last page: write the row into the next free slot
        Page lastPage;
        storage->readPage(table->lastPageId, lastPage);
        newRow.serialize(lastPage.rowData() + slot * rowSize, table->schema);
        storage->writePage(table->lastPageId, lastPage);
        rid.pageId = table->lastPageId;
        rid.slot = slot;
    }

    // Only now record the row in the catalog
    table->rowCount++;
    context->catalog->save();

    if (table->index) {
        table->index->insert(newRow.getValues()[0].intValue, rid);
    }

    if (row) {
        *row = newRow; // Return the inserted row
    }
    rowsInserted++;
    return true;
}

// --- FilterExecutor ---
FilterExecutor::FilterExecutor(ExecutionContext* ctx, std::unique_ptr<AbstractExecutor> child,
                               std::unique_ptr<AbstractExpression> predicate)
    : AbstractExecutor(ctx), child(std::move(child)), predicate(std::move(predicate)) {}

void FilterExecutor::init() {
    child->init();
}

bool FilterExecutor::next(Row* row) {
    while (child->next(row)) {
        if (predicate->evaluate(*row)) {
            return true;
        }
    }
    return false; // EOF
}

// --- IndexScanExecutor ---
IndexScanExecutor::IndexScanExecutor(ExecutionContext* ctx, const TableInfo* table, long long low, long long high)
    : AbstractExecutor(ctx), table(table), low(low), high(high), currentLeaf(nullptr), positionInLeaf(0) {}

void IndexScanExecutor::init() {
    currentLeaf = nullptr;
    positionInLeaf = 0;
    if (low > high) return; // empty range

    // Clamp to the int range so the key can be passed to the tree safely
    int startKey = static_cast<int>(std::max<long long>(low, std::numeric_limits<int>::min()));
    currentLeaf = table->index->findLeaf(startKey);
    if (currentLeaf) {
        const auto& keys = currentLeaf->keys;
        positionInLeaf = std::lower_bound(keys.begin(), keys.end(), startKey) - keys.begin();
    }
}

bool IndexScanExecutor::next(Row* row) {
    while (currentLeaf != nullptr) {
        if (positionInLeaf >= currentLeaf->keys.size()) {
            // End of this leaf: move to the next one
            currentLeaf = currentLeaf->next;
            positionInLeaf = 0;
            continue;
        }

        int key = currentLeaf->keys[positionInLeaf];
        if (key > high) {
            currentLeaf = nullptr; // past the end of the range
            return false;
        }

        RecordId rid = currentLeaf->values[positionInLeaf];
        positionInLeaf++;

        if (row) {
            // Fetch the row from disk
            Page page;
            if (!context->storage->readPage(rid.pageId, page)) {
                throw std::runtime_error("Index points to a missing page.");
            }
            row->deserialize(page.rowData() + rid.slot * table->schema.getRowSize(), table->schema);
        }
        return true;
    }
    return false; // EOF
}
