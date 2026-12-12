#pragma once
#include "Schema.h"
#include "Types.h"
#include "Expression.h"
#include <string>
#include <vector>

// ---------- Tokenizer ----------
// Splits a SQL string into tokens such as: SELECT, *, FROM, users, ;

enum class TokenType {
    IDENTIFIER, // keywords and names: SELECT, users, id
    NUMBER,     // 42, -7
    STRING,     // 'alice'
    SYMBOL,     // ( ) , * ; . = < <= > >=
    END         // end of input
};

struct Token {
    TokenType type;
    std::string text;
};

std::vector<Token> tokenize(const std::string& sql);

// ---------- Statements (the parse tree / AST) ----------

enum class StatementType { CREATE_TABLE, INSERT, SELECT, SHOW_TABLES, DESCRIBE, SET_SCAN };

// SET SCAN = AUTO | INDEX | SEQ  (AUTO lets the optimizer choose)
enum class ScanMode { AUTO, INDEX, SEQ };

struct CreateTableStatement {
    std::string table;
    std::vector<Column> columns;
};

struct InsertStatement {
    std::string table;
    std::vector<std::vector<DBValue>> rows; // VALUES (...), (...)
};

// One condition of a WHERE clause: <column> <op> <value>
struct Condition {
    std::string column;
    CompareOp op;
    DBValue value;
};

struct SelectStatement {
    std::string table;
    std::vector<std::string> columns; // empty means SELECT *
    std::vector<Condition> where;     // all must be true (joined by AND)
    bool explain = false;             // EXPLAIN SELECT ...: show the plan, don't run it
};

// Only the field that matches `type` is filled in
struct Statement {
    StatementType type;
    CreateTableStatement createTable;
    InsertStatement insert;
    SelectStatement select;
    std::string describeTable; // DESCRIBE <table>
    ScanMode scanMode = ScanMode::AUTO; // SET SCAN = ...
};

// ---------- Parser ----------
// A recursive descent parser: one function per grammar rule.
//
//   statement    := create | insert | [EXPLAIN] select | SHOW TABLES | DESCRIBE name
//                   | SET SCAN = (AUTO | INDEX | SEQ)  [;]
//   create       := CREATE TABLE name ( columnDef {, columnDef} )
//   columnDef    := name ( INT | VARCHAR ( number ) )
//   insert       := INSERT INTO name VALUES valueList {, valueList}
//   valueList    := ( value {, value} )
//   select       := SELECT ( * | column {, column} ) FROM name [WHERE condition {AND condition}]
//   condition    := column op value | column BETWEEN value AND value
//   column       := name | table.name
//   op           := = | < | <= | > | >=
//   value        := number | string
//
// Keywords are case-insensitive. Names are stored in lowercase.
class Parser {
private:
    std::vector<Token> tokens;
    size_t pos = 0;

    const Token& peek() const { return tokens[pos]; }
    bool isKeyword(const std::string& keyword) const;
    bool isSymbol(const std::string& symbol) const;
    bool matchSymbol(const std::string& symbol); // consumes the symbol if it is next
    void expectKeyword(const std::string& keyword);
    void expectSymbol(const std::string& symbol);
    std::string parseName();
    std::string parseColumn(std::vector<std::string>& tablePrefixes);
    DBValue parseValue();
    void parseCondition(std::vector<Condition>& where, std::vector<std::string>& tablePrefixes);

    Statement parseCreateTable();
    Statement parseInsert();
    Statement parseSelect();

public:
    explicit Parser(const std::string& sql);

    // Throws std::runtime_error with a "Syntax error" message on bad input
    Statement parse();
};
