#include "../include/Parser.h"
#include "../include/Catalog.h"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace {

std::string toUpper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string toLower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::runtime_error syntaxError(const std::string& message) {
    return std::runtime_error("Syntax error: " + message);
}

std::string describe(const Token& token) {
    return token.type == TokenType::END ? "end of input" : "'" + token.text + "'";
}

} // namespace

// ---------- Tokenizer ----------

std::vector<Token> tokenize(const std::string& sql) {
    std::vector<Token> tokens;
    size_t i = 0;

    while (i < sql.size()) {
        char c = sql[i];

        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
        } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            // Keyword or name
            size_t start = i;
            while (i < sql.size() && (std::isalnum(static_cast<unsigned char>(sql[i])) || sql[i] == '_')) ++i;
            tokens.push_back({TokenType::IDENTIFIER, sql.substr(start, i - start)});
        } else if (std::isdigit(static_cast<unsigned char>(c)) ||
                   (c == '-' && i + 1 < sql.size() && std::isdigit(static_cast<unsigned char>(sql[i + 1])))) {
            // Integer, possibly negative
            size_t start = i++;
            while (i < sql.size() && std::isdigit(static_cast<unsigned char>(sql[i]))) ++i;
            tokens.push_back({TokenType::NUMBER, sql.substr(start, i - start)});
        } else if (c == '\'') {
            // String literal; '' inside a string means a single quote
            std::string value;
            ++i;
            while (true) {
                if (i >= sql.size()) throw syntaxError("unterminated string");
                if (sql[i] == '\'') {
                    if (i + 1 < sql.size() && sql[i + 1] == '\'') {
                        value += '\'';
                        i += 2;
                        continue;
                    }
                    ++i;
                    break;
                }
                value += sql[i++];
            }
            tokens.push_back({TokenType::STRING, value});
        } else if ((c == '<' || c == '>') && i + 1 < sql.size() && sql[i + 1] == '=') {
            tokens.push_back({TokenType::SYMBOL, sql.substr(i, 2)}); // <= or >=
            i += 2;
        } else if (std::string("(),*;.=<>").find(c) != std::string::npos) {
            tokens.push_back({TokenType::SYMBOL, std::string(1, c)});
            ++i;
        } else {
            throw syntaxError(std::string("unexpected character '") + c + "'");
        }
    }

    tokens.push_back({TokenType::END, ""});
    return tokens;
}

// ---------- Parser ----------

Parser::Parser(const std::string& sql) : tokens(tokenize(sql)) {}

bool Parser::isKeyword(const std::string& keyword) const {
    return peek().type == TokenType::IDENTIFIER && toUpper(peek().text) == keyword;
}

bool Parser::isSymbol(const std::string& symbol) const {
    return peek().type == TokenType::SYMBOL && peek().text == symbol;
}

bool Parser::matchSymbol(const std::string& symbol) {
    if (!isSymbol(symbol)) return false;
    ++pos;
    return true;
}

void Parser::expectKeyword(const std::string& keyword) {
    if (!isKeyword(keyword)) {
        throw syntaxError("expected " + keyword + " but found " + describe(peek()));
    }
    ++pos;
}

void Parser::expectSymbol(const std::string& symbol) {
    if (!isSymbol(symbol)) {
        throw syntaxError("expected '" + symbol + "' but found " + describe(peek()));
    }
    ++pos;
}

std::string Parser::parseName() {
    if (peek().type != TokenType::IDENTIFIER) {
        throw syntaxError("expected a name but found " + describe(peek()));
    }
    std::string name = toLower(tokens[pos++].text);
    if (name.size() > MAX_NAME_LENGTH) {
        throw syntaxError("name '" + name + "' is too long (max " +
                          std::to_string(MAX_NAME_LENGTH) + " characters)");
    }
    return name;
}

// column := name | table.name
// The table prefix is remembered so parseSelect can check it after FROM.
std::string Parser::parseColumn(std::vector<std::string>& tablePrefixes) {
    std::string name = parseName();
    if (matchSymbol(".")) {
        tablePrefixes.push_back(name);
        name = parseName();
    }
    return name;
}

DBValue Parser::parseValue() {
    const Token& token = peek();
    if (token.type == TokenType::NUMBER) {
        ++pos;
        try {
            return DBValue(std::stoi(token.text));
        } catch (const std::out_of_range&) {
            throw syntaxError("number " + token.text + " is out of range");
        }
    }
    if (token.type == TokenType::STRING) {
        ++pos;
        return DBValue(token.text);
    }
    throw syntaxError("expected a number or 'string' but found " + describe(token));
}

Statement Parser::parse() {
    Statement statement;
    if (isKeyword("CREATE")) {
        statement = parseCreateTable();
    } else if (isKeyword("INSERT")) {
        statement = parseInsert();
    } else if (isKeyword("SELECT")) {
        statement = parseSelect();
    } else if (isKeyword("SHOW")) {
        ++pos;
        expectKeyword("TABLES");
        statement.type = StatementType::SHOW_TABLES;
    } else if (isKeyword("DESCRIBE")) {
        ++pos;
        statement.type = StatementType::DESCRIBE;
        statement.describeTable = parseName();
    } else if (isKeyword("SET")) {
        ++pos;
        expectKeyword("SCAN");
        expectSymbol("=");
        statement.type = StatementType::SET_SCAN;
        if (isKeyword("AUTO"))       statement.scanMode = ScanMode::AUTO;
        else if (isKeyword("INDEX")) statement.scanMode = ScanMode::INDEX;
        else if (isKeyword("SEQ"))   statement.scanMode = ScanMode::SEQ;
        else throw syntaxError("expected AUTO, INDEX or SEQ but found " + describe(peek()));
        ++pos;
    } else if (isKeyword("EXPLAIN")) {
        ++pos;
        if (!isKeyword("SELECT")) throw syntaxError("EXPLAIN only works with SELECT");
        statement = parseSelect();
        statement.select.explain = true;
    } else {
        throw syntaxError("expected CREATE, INSERT, SELECT, EXPLAIN, SHOW, DESCRIBE or SET but found " + describe(peek()));
    }

    matchSymbol(";"); // optional semicolon
    if (peek().type != TokenType::END) {
        throw syntaxError("unexpected " + describe(peek()) + " at end of statement");
    }
    return statement;
}

// CREATE TABLE name ( columnDef {, columnDef} )
Statement Parser::parseCreateTable() {
    Statement statement;
    statement.type = StatementType::CREATE_TABLE;
    CreateTableStatement& create = statement.createTable;

    expectKeyword("CREATE");
    expectKeyword("TABLE");
    create.table = parseName();
    expectSymbol("(");

    do {
        Column column;
        column.name = parseName();

        if (isKeyword("INT")) {
            ++pos;
            column.type = DataType::INT;
            column.size = sizeof(int);
        } else if (isKeyword("VARCHAR")) {
            ++pos;
            expectSymbol("(");
            if (peek().type != TokenType::NUMBER) {
                throw syntaxError("expected a length after VARCHAR(");
            }
            int length = std::stoi(tokens[pos++].text);
            if (length <= 0 || length > static_cast<int>(MAX_VARCHAR_SIZE)) {
                throw syntaxError("VARCHAR length must be between 1 and " +
                                  std::to_string(MAX_VARCHAR_SIZE));
            }
            expectSymbol(")");
            column.type = DataType::VARCHAR;
            column.size = static_cast<uint32_t>(length);
        } else {
            throw syntaxError("expected INT or VARCHAR but found " + describe(peek()));
        }

        create.columns.push_back(column);
    } while (matchSymbol(","));

    expectSymbol(")");
    return statement;
}

// INSERT INTO name VALUES ( value {, value} ) {, ( ... )}
Statement Parser::parseInsert() {
    Statement statement;
    statement.type = StatementType::INSERT;
    InsertStatement& insert = statement.insert;

    expectKeyword("INSERT");
    expectKeyword("INTO");
    insert.table = parseName();
    expectKeyword("VALUES");

    do {
        expectSymbol("(");
        std::vector<DBValue> row;
        do {
            row.push_back(parseValue());
        } while (matchSymbol(","));
        expectSymbol(")");
        insert.rows.push_back(row);
    } while (matchSymbol(","));

    return statement;
}

// SELECT ( * | name {, name} ) FROM name [WHERE condition {AND condition}]
Statement Parser::parseSelect() {
    Statement statement;
    statement.type = StatementType::SELECT;
    SelectStatement& select = statement.select;

    std::vector<std::string> tablePrefixes; // from columns written as table.name

    expectKeyword("SELECT");
    if (isSymbol("*")) {
        ++pos; // leave select.columns empty
    } else {
        do {
            select.columns.push_back(parseColumn(tablePrefixes));
        } while (matchSymbol(","));
    }

    expectKeyword("FROM");
    select.table = parseName();

    if (isKeyword("WHERE")) {
        ++pos;
        parseCondition(select.where, tablePrefixes);
        while (isKeyword("AND")) {
            ++pos;
            parseCondition(select.where, tablePrefixes);
        }
    }

    // There is only one table, so every prefix must name it
    for (const auto& prefix : tablePrefixes) {
        if (prefix != select.table) {
            throw syntaxError("unknown table '" + prefix + "' in column reference");
        }
    }

    return statement;
}

// condition := name op value | name BETWEEN value AND value
// BETWEEN a AND b is stored as two conditions: >= a and <= b
void Parser::parseCondition(std::vector<Condition>& where, std::vector<std::string>& tablePrefixes) {
    std::string column = parseColumn(tablePrefixes);

    if (isKeyword("BETWEEN")) {
        ++pos;
        DBValue low = parseValue();
        expectKeyword("AND");
        DBValue high = parseValue();
        where.push_back({column, CompareOp::GREATER_EQUAL, low});
        where.push_back({column, CompareOp::LESS_EQUAL, high});
        return;
    }

    CompareOp op;
    if (matchSymbol("="))       op = CompareOp::EQUAL;
    else if (matchSymbol("<=")) op = CompareOp::LESS_EQUAL;
    else if (matchSymbol(">=")) op = CompareOp::GREATER_EQUAL;
    else if (matchSymbol("<"))  op = CompareOp::LESS;
    else if (matchSymbol(">"))  op = CompareOp::GREATER;
    else throw syntaxError("expected =, <, <=, >, >= or BETWEEN but found " + describe(peek()));

    where.push_back({column, op, parseValue()});
}
