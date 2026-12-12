#include "../include/Catalog.h"
#include <stdexcept>

namespace {

const char MAGIC[8] = {'M', 'I', 'N', 'I', 'D', 'B', '\0', '\0'};
const uint32_t FORMAT_VERSION = 1;

// Fixed sizes of the pieces stored on page 0
const uint32_t NAME_FIELD_SIZE = MAX_NAME_LENGTH + 1;
const uint32_t HEADER_SIZE = sizeof(MAGIC) + 3 * sizeof(uint32_t);
const uint32_t COLUMN_ENTRY_SIZE = NAME_FIELD_SIZE + 2 * sizeof(uint32_t);
const uint32_t TABLE_ENTRY_SIZE = NAME_FIELD_SIZE + sizeof(uint32_t)
                                + MAX_COLUMNS * COLUMN_ENTRY_SIZE
                                + 3 * sizeof(uint32_t);

static_assert(HEADER_SIZE + MAX_TABLES * TABLE_ENTRY_SIZE <= PAGE_SIZE,
              "Catalog does not fit on the header page");

// Small helpers that write/read values at a moving offset in the page
void writeU32(Page& page, uint32_t& offset, uint32_t value) {
    std::memcpy(page.data.data() + offset, &value, sizeof(value));
    offset += sizeof(value);
}

uint32_t readU32(const Page& page, uint32_t& offset) {
    uint32_t value;
    std::memcpy(&value, page.data.data() + offset, sizeof(value));
    offset += sizeof(value);
    return value;
}

void writeName(Page& page, uint32_t& offset, const std::string& name) {
    std::memset(page.data.data() + offset, 0, NAME_FIELD_SIZE);
    std::memcpy(page.data.data() + offset, name.c_str(), name.size());
    offset += NAME_FIELD_SIZE;
}

std::string readName(const Page& page, uint32_t& offset) {
    std::string name(page.data.data() + offset); // stops at '\0'
    offset += NAME_FIELD_SIZE;
    return name;
}

} // namespace

Catalog::Catalog(StorageManager* storage)
    : storage(storage), nextFreePageId(HEADER_PAGE_ID + 1) {}

void Catalog::load() {
    if (storage->isEmpty()) {
        // Empty file: this is a new database
        save();
        return;
    }

    Page page;
    if (!storage->readPage(HEADER_PAGE_ID, page)) {
        throw std::runtime_error("Not a MiniDB database file (too small).");
    }

    if (std::memcmp(page.data.data(), MAGIC, sizeof(MAGIC)) != 0) {
        throw std::runtime_error("Not a MiniDB database file (bad magic number).");
    }

    uint32_t offset = sizeof(MAGIC);
    uint32_t version = readU32(page, offset);
    if (version != FORMAT_VERSION) {
        throw std::runtime_error("Unsupported database file version.");
    }
    nextFreePageId = readU32(page, offset);
    uint32_t numTables = readU32(page, offset);

    tables.clear();
    for (uint32_t t = 0; t < numTables; ++t) {
        auto table = std::make_unique<TableInfo>();
        uint32_t entryStart = offset;

        table->name = readName(page, offset);
        uint32_t numColumns = readU32(page, offset);

        std::vector<Column> columns;
        for (uint32_t c = 0; c < MAX_COLUMNS; ++c) {
            Column col;
            col.name = readName(page, offset);
            col.type = static_cast<DataType>(readU32(page, offset));
            col.size = readU32(page, offset);
            if (c < numColumns) columns.push_back(col);
        }
        table->schema = Schema(columns);

        table->firstPageId = readU32(page, offset);
        table->lastPageId = readU32(page, offset);
        table->rowCount = readU32(page, offset);

        if (!columns.empty() && columns[0].type == DataType::INT) {
            table->index = std::make_unique<BPlusTree<int, RecordId>>(INDEX_ORDER); // filled by Database
        }

        offset = entryStart + TABLE_ENTRY_SIZE;
        tables.push_back(std::move(table));
    }
}

void Catalog::save() {
    Page page;
    std::memcpy(page.data.data(), MAGIC, sizeof(MAGIC));

    uint32_t offset = sizeof(MAGIC);
    writeU32(page, offset, FORMAT_VERSION);
    writeU32(page, offset, nextFreePageId);
    writeU32(page, offset, static_cast<uint32_t>(tables.size()));

    for (const auto& table : tables) {
        uint32_t entryStart = offset;
        const auto& columns = table->schema.getColumns();

        writeName(page, offset, table->name);
        writeU32(page, offset, static_cast<uint32_t>(columns.size()));

        for (uint32_t c = 0; c < MAX_COLUMNS; ++c) {
            if (c < columns.size()) {
                writeName(page, offset, columns[c].name);
                writeU32(page, offset, static_cast<uint32_t>(columns[c].type));
                writeU32(page, offset, columns[c].size);
            } else {
                offset += COLUMN_ENTRY_SIZE; // unused slot, left as zeros
            }
        }

        writeU32(page, offset, table->firstPageId);
        writeU32(page, offset, table->lastPageId);
        writeU32(page, offset, table->rowCount);

        offset = entryStart + TABLE_ENTRY_SIZE;
    }

    if (!storage->writePage(HEADER_PAGE_ID, page)) {
        throw std::runtime_error("Failed to write the catalog page.");
    }
}

TableInfo* Catalog::getTable(const std::string& name) {
    for (auto& table : tables) {
        if (table->name == name) return table.get();
    }
    return nullptr;
}

TableInfo* Catalog::createTable(const std::string& name, const Schema& schema) {
    if (getTable(name) != nullptr) {
        throw std::runtime_error("Table '" + name + "' already exists.");
    }
    if (tables.size() >= MAX_TABLES) {
        throw std::runtime_error("Too many tables (max " + std::to_string(MAX_TABLES) + ").");
    }

    auto table = std::make_unique<TableInfo>();
    table->name = name;
    table->schema = schema;

    // Give the table an empty first data page
    table->firstPageId = allocatePage();
    table->lastPageId = table->firstPageId;
    Page emptyPage;
    if (!storage->writePage(table->firstPageId, emptyPage)) {
        throw std::runtime_error("Failed to write a data page.");
    }

    const auto& columns = schema.getColumns();
    if (!columns.empty() && columns[0].type == DataType::INT) {
        table->index = std::make_unique<BPlusTree<int, RecordId>>(INDEX_ORDER);
    }

    tables.push_back(std::move(table));
    save();
    return tables.back().get();
}

uint32_t Catalog::allocatePage() {
    return nextFreePageId++;
}
