#include "../include/Database.h"
#include <set>
#include <stdexcept>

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
            table->index->insert(row.getValues()[0].intValue, row);
        }
    }
}

QueryResult Database::execute(const std::string& sql) {
    Parser parser(sql);
    Statement statement = parser.parse();

    switch (statement.type) {
        case StatementType::CREATE_TABLE: return executeCreateTable(statement.createTable);
        case StatementType::INSERT:       return executeInsert(statement.insert);
        case StatementType::SELECT:       return executeSelect(statement.select);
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
            Row existing;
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

    // Choose the plan:
    //   WHERE on the primary key -> IndexScan (B+ Tree lookup)
    //   WHERE on another column  -> SeqScan + Filter
    //   no WHERE                 -> SeqScan
    std::unique_ptr<AbstractExecutor> plan;
    if (stmt.hasWhere) {
        int whereIdx = schema.getColumnIndex(stmt.whereColumn);
        if (whereIdx < 0) throw std::runtime_error("Unknown column '" + stmt.whereColumn + "'.");
        if (columns[whereIdx].type != stmt.whereValue.type) {
            throw std::runtime_error("Wrong type in WHERE for column '" + stmt.whereColumn + "'.");
        }

        if (whereIdx == 0 && table->index) {
            plan = std::make_unique<IndexScanExecutor>(&context, table->index.get(),
                                                       stmt.whereValue.intValue);
        } else {
            auto scan = std::make_unique<SeqScanExecutor>(&context, table);
            auto predicate = std::make_unique<ComparisonExpression>(whereIdx, stmt.whereValue);
            plan = std::make_unique<FilterExecutor>(&context, std::move(scan),
                                                    std::move(predicate), schema);
        }
    } else {
        plan = std::make_unique<SeqScanExecutor>(&context, table);
    }

    QueryResult result;
    for (int idx : outputColumns) result.columns.push_back(columns[idx].name);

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
