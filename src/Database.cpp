#include "../include/Database.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace {

// Cost model constants. Unit: 1.0 = fetching one row through the index
// (walk to the RecordId, read its page, decode the row).
//
// A sequential scan reads pages in order and decodes every row; measured
// per row, that costs about 3% of an index fetch (median over 9 table
// shapes was 2.7%-3.1% across runs, individual shapes 1.8%-5.6%;
// see benchmarks/calibrate_cost_model.py).
// So the index wins while fewer than ~3% of the rows match.
constexpr double INDEX_ROW_COST = 1.0;
constexpr double SEQ_ROW_COST = 0.03;

} // namespace

Database::Database(const std::string& filename)
    : storage(filename), catalog(&storage) {
    context.storage = &storage;
    context.catalog = &catalog;

    catalog.load();
    rebuildIndexes();
}

void Database::rebuildIndexes() {
    for (const auto& table : catalog.getTables()) {
        if (!table->index) continue;

        SeqScanExecutor scan(&context, table.get());
        scan.init();
        Row row;
        while (scan.next(&row)) {
            table->index->insert(row.getValues()[0].intValue, scan.lastRecordId());
        }
        refreshStatistics(table.get());
    }
}

void Database::refreshStatistics(TableInfo* table) {
    if (!table->index) return;

    uint64_t builtFrom = table->keyHistogram.getTotalCount();
    uint64_t current = table->rowCount;
    bool stale = current != builtFrom && (current - builtFrom) * 5 >= builtFrom;
    if (!stale) return;

    // The index already holds every key in sorted order: walk its leaves
    std::vector<int> keys;
    keys.reserve(current);
    for (auto* leaf = table->index->firstLeaf(); leaf != nullptr; leaf = leaf->next) {
        keys.insert(keys.end(), leaf->keys.begin(), leaf->keys.end());
    }
    table->keyHistogram.build(keys);
}

QueryResult Database::execute(const std::string& sql) {
    Parser parser(sql);
    Statement statement = parser.parse();

    switch (statement.type) {
        case StatementType::CREATE_TABLE: return executeCreateTable(statement.createTable);
        case StatementType::INSERT:       return executeInsert(statement.insert);
        case StatementType::SELECT:       return executeSelect(statement.select);
        case StatementType::SHOW_TABLES:  return executeShowTables();
        case StatementType::DESCRIBE:     return executeDescribe(statement.describeTable);
        case StatementType::SET_SCAN: {
            scanMode = statement.scanMode;
            QueryResult result;
            const char* names[] = {"AUTO", "INDEX", "SEQ"};
            result.message = std::string("Scan mode set to ") + names[static_cast<int>(scanMode)] + ".";
            return result;
        }
    }
    throw std::runtime_error("Unknown statement.");
}

QueryResult Database::executeCreateTable(const CreateTableStatement& stmt) {
    if (stmt.columns.size() > MAX_COLUMNS) {
        throw std::runtime_error("Too many columns (max " + std::to_string(MAX_COLUMNS) + ").");
    }

    std::set<std::string> names;
    for (const auto& column : stmt.columns) {
        if (!names.insert(column.name).second) {
            throw std::runtime_error("Duplicate column name '" + column.name + "'.");
        }
    }

    catalog.createTable(stmt.table, Schema(stmt.columns));

    QueryResult result;
    result.message = "Table '" + stmt.table + "' created.";
    return result;
}

QueryResult Database::executeInsert(const InsertStatement& stmt) {
    TableInfo* table = catalog.getTable(stmt.table);
    if (!table) throw std::runtime_error("Table '" + stmt.table + "' does not exist.");

    const auto& columns = table->schema.getColumns();
    std::vector<Row> rows;
    std::set<int> newKeys;

    // Check every row before writing anything, so a bad row
    // does not leave half of the statement inserted.
    for (const auto& values : stmt.rows) {
        if (values.size() != columns.size()) {
            throw std::runtime_error("Expected " + std::to_string(columns.size()) +
                                     " values but got " + std::to_string(values.size()) + ".");
        }
        for (size_t i = 0; i < columns.size(); ++i) {
            if (values[i].type != columns[i].type) {
                throw std::runtime_error("Wrong type for column '" + columns[i].name + "'.");
            }
            if (columns[i].type == DataType::VARCHAR && values[i].stringValue.size() > columns[i].size) {
                throw std::runtime_error("Value too long for column '" + columns[i].name +
                                         "' (max " + std::to_string(columns[i].size) + ").");
            }
        }

        // The first INT column is the primary key: it must be unique
        if (table->index) {
            int key = values[0].intValue;
            RecordId existing;
            if (table->index->search(key, existing) || !newKeys.insert(key).second) {
                throw std::runtime_error("Duplicate primary key " + std::to_string(key) + ".");
            }
        }

        rows.push_back(Row(values));
    }

    InsertExecutor insert(&context, table, rows);
    insert.init();
    size_t count = 0;
    while (insert.next(nullptr)) count++;

    QueryResult result;
    result.message = "Inserted " + std::to_string(count) + (count == 1 ? " row." : " rows.");
    return result;
}

AccessPlan Database::chooseAccessPlan(TableInfo* table, const std::vector<Condition>& where) {
    AccessPlan plan;
    if (!table->index) return plan; // no index: sequential scan is the only option

    // 1. Turn the conditions on the primary key into one range [low, high]
    const std::string& keyColumn = table->schema.getColumns()[0].name;
    plan.low = std::numeric_limits<int>::min();
    plan.high = std::numeric_limits<int>::max();
    for (const auto& cond : where) {
        if (cond.column != keyColumn) continue;
        long long v = cond.value.intValue;
        plan.hasKeyRange = true;
        switch (cond.op) {
            case CompareOp::EQUAL:         plan.low = std::max(plan.low, v); plan.high = std::min(plan.high, v); break;
            case CompareOp::LESS:          plan.high = std::min(plan.high, v - 1); break;
            case CompareOp::LESS_EQUAL:    plan.high = std::min(plan.high, v); break;
            case CompareOp::GREATER:       plan.low = std::max(plan.low, v + 1); break;
            case CompareOp::GREATER_EQUAL: plan.low = std::max(plan.low, v); break;
        }
    }
    if (!plan.hasKeyRange) return plan;

    // 2. Estimate how many rows are in the range, using the histogram.
    //    Scale up if rows were added since the histogram was built.
    refreshStatistics(table);
    const Histogram& histogram = table->keyHistogram;
    double rows = 0;
    if (histogram.getTotalCount() > 0) {
        rows = histogram.estimate(plan.low, plan.high) *
               (static_cast<double>(table->rowCount) / histogram.getTotalCount());
    }
    // Keys are unique, so a range can never hold more rows than integers in it
    double rangeSize = plan.low > plan.high ? 0 : static_cast<double>(plan.high - plan.low + 1);
    plan.estimatedRows = std::min({rows, rangeSize, static_cast<double>(table->rowCount)});

    // 3. Cost model (calibrated by measurement, see the constants above)
    //    Index scan: pay for each matching row, fetched one by one.
    //    Sequential scan: pay a smaller amount for every row in the table.
    plan.indexScanCost = plan.estimatedRows * INDEX_ROW_COST;
    plan.seqScanCost = table->rowCount * SEQ_ROW_COST;
    plan.useIndex = plan.indexScanCost <= plan.seqScanCost;

    // 4. SET SCAN can override the choice (for benchmarking)
    if (scanMode != ScanMode::AUTO) {
        plan.useIndex = (scanMode == ScanMode::INDEX);
        plan.forced = true;
    }
    return plan;
}

QueryResult Database::executeSelect(const SelectStatement& stmt) {
    TableInfo* table = catalog.getTable(stmt.table);
    if (!table) throw std::runtime_error("Table '" + stmt.table + "' does not exist.");

    const Schema& schema = table->schema;
    const auto& columns = schema.getColumns();

    // Which columns to return (SELECT * means all of them)
    std::vector<int> outputColumns;
    if (stmt.columns.empty()) {
        for (size_t i = 0; i < columns.size(); ++i) outputColumns.push_back(static_cast<int>(i));
    } else {
        for (const auto& name : stmt.columns) {
            int idx = schema.getColumnIndex(name);
            if (idx < 0) throw std::runtime_error("Unknown column '" + name + "'.");
            outputColumns.push_back(idx);
        }
    }

    for (const auto& cond : stmt.where) {
        int idx = schema.getColumnIndex(cond.column);
        if (idx < 0) throw std::runtime_error("Unknown column '" + cond.column + "'.");
        if (columns[idx].type != cond.value.type) {
            throw std::runtime_error("Wrong type in WHERE for column '" + cond.column + "'.");
        }
    }

    AccessPlan access = chooseAccessPlan(table, stmt.where);

    // Build the executor tree:
    //   IndexScan(range) or SeqScan, then a Filter for the conditions
    //   the scan does not already guarantee.
    std::unique_ptr<AbstractExecutor> plan;
    if (access.useIndex) {
        plan = std::make_unique<IndexScanExecutor>(&context, table, access.low, access.high);
    } else {
        plan = std::make_unique<SeqScanExecutor>(&context, table);
    }

    std::unique_ptr<AbstractExpression> predicate;
    std::vector<std::string> filterText;
    for (const auto& cond : stmt.where) {
        int idx = schema.getColumnIndex(cond.column);
        if (access.useIndex && idx == 0) continue; // already handled by the index range

        auto comparison = std::make_unique<ComparisonExpression>(idx, cond.op, cond.value);
        predicate = predicate ? std::make_unique<AndExpression>(std::move(predicate), std::move(comparison))
                              : std::unique_ptr<AbstractExpression>(std::move(comparison));

        std::string valueText = cond.value.type == DataType::INT ? std::to_string(cond.value.intValue)
                                                                 : "'" + cond.value.stringValue + "'";
        filterText.push_back(cond.column + " " + toString(cond.op) + " " + valueText);
    }
    if (predicate) {
        plan = std::make_unique<FilterExecutor>(&context, std::move(plan), std::move(predicate));
    }

    QueryResult result;

    if (stmt.explain) {
        auto line = [&result](const std::string& text) { result.rows.push_back({DBValue(text)}); };
        auto number = [](double x) {
            if (x >= 10) return std::to_string(static_cast<long long>(std::llround(x)));
            std::string text = std::to_string(std::round(x * 10) / 10); // one decimal for small numbers
            return text.substr(0, text.find('.') + 2);
        };
        result.columns = {"plan"};
        result.columnTypes = {DataType::VARCHAR};

        const std::string& key = columns[0].name;
        if (access.useIndex) {
            std::string range;
            if (access.low > access.high) {
                range = "empty range: no row can match";
            } else if (access.low == access.high) {
                range = key + " = " + std::to_string(access.low);
            } else {
                if (access.low > std::numeric_limits<int>::min()) range = key + " >= " + std::to_string(access.low);
                if (access.high < std::numeric_limits<int>::max()) {
                    range += (range.empty() ? "" : " AND ") + key + " <= " + std::to_string(access.high);
                }
            }
            line("IndexScan on " + table->name + " (" + range + ")");
        } else {
            line("SeqScan on " + table->name);
        }

        if (!filterText.empty()) {
            std::string text = "Filter: " + filterText[0];
            for (size_t i = 1; i < filterText.size(); ++i) text += " AND " + filterText[i];
            line(text);
        }

        if (access.hasKeyRange) {
            line("Estimated rows: " + number(access.estimatedRows) + " of " + std::to_string(table->rowCount));
            line("Cost (1 = one row fetched through the index): index scan = " +
                 number(access.indexScanCost) + ", sequential scan = " + number(access.seqScanCost));
            if (access.forced) line("Plan forced by SET SCAN");
        } else {
            line("No condition on the primary key, so the index cannot help");
        }
        result.message = "";
        return result;
    }

    for (int idx : outputColumns) {
        result.columns.push_back(columns[idx].name);
        result.columnTypes.push_back(columns[idx].type);
    }

    plan->init();
    Row row;
    while (plan->next(&row)) {
        std::vector<DBValue> output;
        for (int idx : outputColumns) output.push_back(row.getValues()[idx]);
        result.rows.push_back(output);
    }

    size_t count = result.rows.size();
    result.message = "(" + std::to_string(count) + (count == 1 ? " row)" : " rows)");
    return result;
}

QueryResult Database::executeShowTables() {
    QueryResult result;
    result.columns = {"table_name"};
    result.columnTypes = {DataType::VARCHAR};
    for (const auto& table : catalog.getTables()) {
        result.rows.push_back({DBValue(table->name)});
    }
    size_t count = result.rows.size();
    result.message = "(" + std::to_string(count) + (count == 1 ? " table)" : " tables)");
    return result;
}

QueryResult Database::executeDescribe(const std::string& tableName) {
    TableInfo* table = catalog.getTable(tableName);
    if (!table) throw std::runtime_error("Table '" + tableName + "' does not exist.");

    QueryResult result;
    result.columns = {"column_name", "type", "primary_key"};
    result.columnTypes = {DataType::VARCHAR, DataType::VARCHAR, DataType::VARCHAR};

    const auto& columns = table->schema.getColumns();
    for (size_t i = 0; i < columns.size(); ++i) {
        std::string type = columns[i].type == DataType::INT
                               ? "INT"
                               : "VARCHAR(" + std::to_string(columns[i].size) + ")";
        bool isKey = (i == 0 && table->index != nullptr);
        result.rows.push_back({DBValue(columns[i].name), DBValue(type), DBValue(isKey ? "YES" : "NO")});
    }
    result.message = "(" + std::to_string(columns.size()) + " columns)";
    return result;
}
