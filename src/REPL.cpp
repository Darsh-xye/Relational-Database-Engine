#include "../include/REPL.h"
#include <algorithm>
#include <iostream>
#include <string>

REPL::REPL(Database* db) : db(db) {}

void REPL::start() {
    std::cout << "Welcome to the C++ DB Engine REPL." << std::endl;
    std::cout << "Supported statements:" << std::endl;
    std::cout << "  CREATE TABLE users (id INT, name VARCHAR(32));" << std::endl;
    std::cout << "  INSERT INTO users VALUES (1, 'alice'), (2, 'bob');" << std::endl;
    std::cout << "  SELECT * FROM users;" << std::endl;
    std::cout << "  SELECT name FROM users WHERE id BETWEEN 1 AND 10;" << std::endl;
    std::cout << "  EXPLAIN SELECT * FROM users WHERE id > 5;" << std::endl;
    std::cout << "  SHOW TABLES;   DESCRIBE users;" << std::endl;
    std::cout << "  EXIT" << std::endl;

    std::string line;
    while (true) {
        std::cout << "db> ";
        if (!std::getline(std::cin, line)) break;

        // Trim spaces
        line.erase(0, line.find_first_not_of(" \t\r"));
        line.erase(line.find_last_not_of(" \t\r") + 1);
        if (line.empty()) continue;

        std::string upper = line;
        std::transform(upper.begin(), upper.end(), upper.begin(), ::toupper);
        if (upper == "EXIT" || upper == "EXIT;" || upper == "QUIT" || upper == "QUIT;") break;

        try {
            printResult(db->execute(line));
        } catch (const std::exception& e) {
            std::cout << "Error: " << e.what() << std::endl;
        }
    }
}

void REPL::printResult(const QueryResult& result) {
    if (!result.columns.empty()) {
        for (size_t i = 0; i < result.columns.size(); ++i) {
            std::cout << (i ? " | " : "") << result.columns[i];
        }
        std::cout << std::endl;

        for (const auto& row : result.rows) {
            for (size_t i = 0; i < row.size(); ++i) {
                std::cout << (i ? " | " : "");
                if (row[i].type == DataType::INT) std::cout << row[i].intValue;
                else std::cout << row[i].stringValue;
            }
            std::cout << std::endl;
        }
    }
    if (!result.message.empty()) std::cout << result.message << std::endl;
}
