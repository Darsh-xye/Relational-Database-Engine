#include <gtest/gtest.h>
#include "Parser.h"

TEST(Tokenizer, SplitsKeywordsNumbersStringsAndSymbols) {
    auto tokens = tokenize("SELECT * FROM t WHERE id >= -5 AND name = 'it''s';");
    std::vector<std::string> texts;
    for (const auto& t : tokens) texts.push_back(t.text);

    std::vector<std::string> expected = {"SELECT", "*", "FROM", "t", "WHERE", "id", ">=", "-5",
                                         "AND", "name", "=", "it's", ";", ""};
    EXPECT_EQ(texts, expected);
    EXPECT_EQ(tokens[7].type, TokenType::NUMBER);
    EXPECT_EQ(tokens[11].type, TokenType::STRING);
    EXPECT_EQ(tokens.back().type, TokenType::END);
}

TEST(Tokenizer, RejectsUnterminatedString) {
    EXPECT_THROW(tokenize("SELECT * FROM t WHERE name = 'abc"), std::runtime_error);
}

TEST(Parser, CreateTable) {
    Statement s = Parser("create table Users (ID int, name varchar(20))").parse();
    ASSERT_EQ(s.type, StatementType::CREATE_TABLE);
    EXPECT_EQ(s.createTable.table, "users"); // names are lowercased
    ASSERT_EQ(s.createTable.columns.size(), 2u);
    EXPECT_EQ(s.createTable.columns[0].name, "id");
    EXPECT_EQ(s.createTable.columns[0].type, DataType::INT);
    EXPECT_EQ(s.createTable.columns[1].type, DataType::VARCHAR);
    EXPECT_EQ(s.createTable.columns[1].size, 20u);
}

TEST(Parser, InsertWithSeveralRows) {
    Statement s = Parser("INSERT INTO t VALUES (1, 'a'), (2, 'b');").parse();
    ASSERT_EQ(s.type, StatementType::INSERT);
    ASSERT_EQ(s.insert.rows.size(), 2u);
    EXPECT_EQ(s.insert.rows[1][0].intValue, 2);
    EXPECT_EQ(s.insert.rows[1][1].stringValue, "b");
}

TEST(Parser, SelectWithColumnsAndConditions) {
    Statement s = Parser("SELECT t.id, name FROM t WHERE t.id > 5 AND name = 'x'").parse();
    ASSERT_EQ(s.type, StatementType::SELECT);
    EXPECT_EQ(s.select.columns, (std::vector<std::string>{"id", "name"}));
    ASSERT_EQ(s.select.where.size(), 2u);
    EXPECT_EQ(s.select.where[0].column, "id");
    EXPECT_EQ(s.select.where[0].op, CompareOp::GREATER);
    EXPECT_EQ(s.select.where[1].value.stringValue, "x");
}

TEST(Parser, BetweenBecomesTwoConditions) {
    Statement s = Parser("SELECT * FROM t WHERE id BETWEEN 10 AND 20").parse();
    ASSERT_EQ(s.select.where.size(), 2u);
    EXPECT_EQ(s.select.where[0].op, CompareOp::GREATER_EQUAL);
    EXPECT_EQ(s.select.where[0].value.intValue, 10);
    EXPECT_EQ(s.select.where[1].op, CompareOp::LESS_EQUAL);
    EXPECT_EQ(s.select.where[1].value.intValue, 20);
}

TEST(Parser, ExplainShowAndDescribe) {
    EXPECT_TRUE(Parser("EXPLAIN SELECT * FROM t").parse().select.explain);
    EXPECT_EQ(Parser("SHOW TABLES").parse().type, StatementType::SHOW_TABLES);
    Statement d = Parser("DESCRIBE t").parse();
    EXPECT_EQ(d.type, StatementType::DESCRIBE);
    EXPECT_EQ(d.describeTable, "t");
}

TEST(Parser, SetScan) {
    Statement s = Parser("SET SCAN = index;").parse();
    EXPECT_EQ(s.type, StatementType::SET_SCAN);
    EXPECT_EQ(s.scanMode, ScanMode::INDEX);
    EXPECT_THROW(Parser("SET SCAN = FAST").parse(), std::runtime_error);
}

TEST(Parser, SyntaxErrors) {
    for (const char* sql : {"SELEC * FROM t", "SELECT * t", "SELECT * FROM t WHERE id", "SELECT * FROM t extra",
                            "CREATE TABLE t (id FLOAT)", "CREATE TABLE t (name VARCHAR(0))",
                            "INSERT INTO t VALUES (1", "SELECT other.id FROM t", "SELECT * FROM t WHERE id = 99999999999"}) {
        EXPECT_THROW(Parser(sql).parse(), std::runtime_error) << sql;
    }
}
