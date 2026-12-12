#include <gtest/gtest.h>
#include "Database.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <random>
#include <set>

namespace {

// Gives each test its own database file and deletes it afterwards
class DatabaseTest : public ::testing::Test {
protected:
    std::string path;

    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        path = std::string("test_") + info->name() + ".db";
        std::remove(path.c_str());
    }
    void TearDown() override { std::remove(path.c_str()); }

    static std::vector<int> ids(const QueryResult& result) {
        std::vector<int> out;
        for (const auto& row : result.rows) out.push_back(row[0].intValue);
        return out;
    }

    static std::string firstPlanLine(Database& db, const std::string& select) {
        return db.execute("EXPLAIN " + select).rows.at(0).at(0).stringValue;
    }
};

} // namespace

TEST_F(DatabaseTest, CreateInsertSelect) {
    Database db(path);
    db.execute("CREATE TABLE users (id INT, name VARCHAR(16))");
    EXPECT_EQ(db.execute("INSERT INTO users VALUES (1, 'alice'), (2, 'bob')").message, "Inserted 2 rows.");

    QueryResult r = db.execute("SELECT name, id FROM users WHERE id = 2");
    EXPECT_EQ(r.columns, (std::vector<std::string>{"name", "id"}));
    ASSERT_EQ(r.rows.size(), 1u);
    EXPECT_EQ(r.rows[0][0].stringValue, "bob");
    EXPECT_EQ(r.rows[0][1].intValue, 2);
}

TEST_F(DatabaseTest, DataSurvivesReopenAndNewRowsAreAppended) {
    {
        Database db(path);
        db.execute("CREATE TABLE users (id INT, name VARCHAR(16))");
        db.execute("INSERT INTO users VALUES (1, 'alice'), (2, 'bob')");
    }
    {
        Database db(path); // index and statistics are rebuilt here
        EXPECT_EQ(db.execute("SELECT * FROM users WHERE id = 1").rows.at(0).at(1).stringValue, "alice");
        db.execute("INSERT INTO users VALUES (3, 'carol')");
    }
    Database db(path);
    EXPECT_EQ(ids(db.execute("SELECT * FROM users")), (std::vector<int>{1, 2, 3}));
}

TEST_F(DatabaseTest, TwoTablesSpanningManyPages) {
    {
        Database db(path);
        db.execute("CREATE TABLE a (id INT, v VARCHAR(100))");
        db.execute("CREATE TABLE b (id INT, v VARCHAR(100))");
        for (int i = 0; i < 1000; ++i) { // interleaved inserts: the tables' pages alternate in the file
            db.execute("INSERT INTO a VALUES (" + std::to_string(i) + ", 'a')");
            db.execute("INSERT INTO b VALUES (" + std::to_string(-i) + ", 'b')");
        }
    }
    Database db(path);
    QueryResult a = db.execute("SELECT * FROM a");
    QueryResult b = db.execute("SELECT * FROM b WHERE v = 'b'");
    ASSERT_EQ(a.rows.size(), 1000u);
    ASSERT_EQ(b.rows.size(), 1000u);
    EXPECT_EQ(a.rows[999][0].intValue, 999);
    EXPECT_EQ(b.rows[999][0].intValue, -999);
}

TEST_F(DatabaseTest, DuplicateKeyRejectsTheWholeStatement) {
    Database db(path);
    db.execute("CREATE TABLE t (id INT, v INT)");
    db.execute("INSERT INTO t VALUES (1, 1)");
    EXPECT_THROW(db.execute("INSERT INTO t VALUES (1, 2)"), std::runtime_error);
    EXPECT_THROW(db.execute("INSERT INTO t VALUES (5, 1), (5, 2)"), std::runtime_error);
    EXPECT_THROW(db.execute("INSERT INTO t VALUES (6, 1), (1, 2)"), std::runtime_error);
    EXPECT_EQ(ids(db.execute("SELECT * FROM t")), (std::vector<int>{1}));
}

TEST_F(DatabaseTest, SchemaErrors) {
    Database db(path);
    db.execute("CREATE TABLE t (id INT, name VARCHAR(3))");
    EXPECT_THROW(db.execute("CREATE TABLE t (x INT)"), std::runtime_error);            // exists
    EXPECT_THROW(db.execute("CREATE TABLE u (x INT, x INT)"), std::runtime_error);     // duplicate column
    EXPECT_THROW(db.execute("INSERT INTO t VALUES ('a', 'b')"), std::runtime_error);   // wrong type
    EXPECT_THROW(db.execute("INSERT INTO t VALUES (1, 'long')"), std::runtime_error);  // too long
    EXPECT_THROW(db.execute("INSERT INTO t VALUES (1)"), std::runtime_error);          // too few values
    EXPECT_THROW(db.execute("SELECT * FROM nope"), std::runtime_error);
    EXPECT_THROW(db.execute("SELECT zz FROM t"), std::runtime_error);
    EXPECT_THROW(db.execute("SELECT * FROM t WHERE id = 'x'"), std::runtime_error);
}

TEST_F(DatabaseTest, RangeQueriesMatchBruteForce) {
    std::mt19937 rng(123);
    std::vector<int> keys(3000);
    for (int i = 0; i < 3000; ++i) keys[i] = i * 7 - 9000;
    std::shuffle(keys.begin(), keys.end(), rng); // disk order differs from key order

    Database db(path);
    db.execute("CREATE TABLE t (id INT, v INT)");
    for (size_t i = 0; i < keys.size(); i += 300) {
        std::string sql = "INSERT INTO t VALUES ";
        for (size_t j = i; j < i + 300; ++j) {
            sql += (j > i ? ", (" : "(") + std::to_string(keys[j]) + ", " + std::to_string(keys[j] % 5) + ")";
        }
        db.execute(sql);
    }
    std::set<int> keySet(keys.begin(), keys.end());

    std::uniform_int_distribution<int> start(-10000, 13000);
    std::uniform_int_distribution<int> width(0, 4000);
    for (int q = 0; q < 200; ++q) {
        int low = start(rng);
        int high = low + (q % 4 == 0 ? width(rng) / 100 : width(rng)); // mix of narrow and wide
        std::string sql = "SELECT * FROM t WHERE id BETWEEN " + std::to_string(low) + " AND " + std::to_string(high);

        std::vector<int> expected(keySet.lower_bound(low), keySet.upper_bound(high));
        std::vector<int> got = ids(db.execute(sql));
        std::sort(got.begin(), got.end());
        ASSERT_EQ(got, expected) << sql;
    }

    // Other operators, combined with a non-key filter
    std::vector<int> got = ids(db.execute("SELECT * FROM t WHERE id > 0 AND id <= 700 AND v = 0"));
    std::vector<int> expected;
    for (int k : keySet) if (k > 0 && k <= 700 && k % 5 == 0) expected.push_back(k);
    std::sort(got.begin(), got.end());
    EXPECT_EQ(got, expected);
}

TEST_F(DatabaseTest, OptimizerUsesIndexOnlyForNarrowRanges) {
    Database db(path);
    db.execute("CREATE TABLE t (id INT, v INT)");
    for (int i = 0; i < 5000; i += 500) {
        std::string sql = "INSERT INTO t VALUES ";
        for (int j = i; j < i + 500; ++j) sql += (j > i ? ", (" : "(") + std::to_string(j) + ", 0)";
        db.execute(sql);
    }

    EXPECT_EQ(firstPlanLine(db, "SELECT * FROM t WHERE id = 42").rfind("IndexScan", 0), 0u);
    EXPECT_EQ(firstPlanLine(db, "SELECT * FROM t WHERE id BETWEEN 100 AND 105").rfind("IndexScan", 0), 0u);
    EXPECT_EQ(firstPlanLine(db, "SELECT * FROM t WHERE id > 100"), "SeqScan on t");
    EXPECT_EQ(firstPlanLine(db, "SELECT * FROM t WHERE v = 0"), "SeqScan on t"); // no key condition
}

TEST_F(DatabaseTest, SetScanForcesAPlanWithoutChangingResults) {
    Database db(path);
    db.execute("CREATE TABLE t (id INT, v INT)");
    std::string sql = "INSERT INTO t VALUES ";
    for (int i = 0; i < 2000; ++i) sql += (i ? ", (" : "(") + std::to_string(i) + ", 0)";
    db.execute(sql);

    const std::string wide = "SELECT * FROM t WHERE id >= 10";
    const std::string narrow = "SELECT * FROM t WHERE id BETWEEN 5 AND 7";
    std::vector<int> wideResult = ids(db.execute(wide));
    std::vector<int> narrowResult = ids(db.execute(narrow));

    db.execute("SET SCAN = INDEX");
    EXPECT_EQ(firstPlanLine(db, wide).rfind("IndexScan", 0), 0u);
    EXPECT_EQ(ids(db.execute(wide)), wideResult);

    db.execute("SET SCAN = SEQ");
    EXPECT_EQ(firstPlanLine(db, narrow), "SeqScan on t");
    EXPECT_EQ(ids(db.execute(narrow)), narrowResult);

    db.execute("SET SCAN = AUTO");
    EXPECT_EQ(firstPlanLine(db, wide), "SeqScan on t");
}

TEST_F(DatabaseTest, ShowTablesAndDescribe) {
    Database db(path);
    db.execute("CREATE TABLE a (id INT, name VARCHAR(8))");
    db.execute("CREATE TABLE b (name VARCHAR(8), id INT)");

    QueryResult tables = db.execute("SHOW TABLES");
    ASSERT_EQ(tables.rows.size(), 2u);
    EXPECT_EQ(tables.rows[1][0].stringValue, "b");

    QueryResult a = db.execute("DESCRIBE a");
    EXPECT_EQ(a.rows[0][1].stringValue, "INT");
    EXPECT_EQ(a.rows[0][2].stringValue, "YES");
    EXPECT_EQ(a.rows[1][1].stringValue, "VARCHAR(8)");

    // A table whose first column is not an INT has no primary key index
    EXPECT_EQ(db.execute("DESCRIBE b").rows[0][2].stringValue, "NO");
}

TEST_F(DatabaseTest, RefusesFilesThatAreNotDatabases) {
    {
        std::ofstream out(path, std::ios::binary);
        out << std::string(5000, 'x');
    }
    EXPECT_THROW(Database db(path), std::runtime_error);
}

#ifndef _WIN32
TEST_F(DatabaseTest, SecondOpenOfTheSameFileIsRefused) {
    Database first(path);
    EXPECT_THROW(Database second(path), std::runtime_error);
}
#endif
