#pragma once
#include "Database.h"

class REPL {
private:
    Database* db;

    void printResult(const QueryResult& result);

public:
    explicit REPL(Database* db);
    void start();
};
