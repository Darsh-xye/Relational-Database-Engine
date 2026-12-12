#include <iostream>
#include "include/Database.h"
#include "include/REPL.h"

// Usage: db_engine [database file]   (default: minidb.db)
int main(int argc, char* argv[]) {
    std::string filename = argc > 1 ? argv[1] : "minidb.db";

    try {
        Database db(filename);
        std::cout << "Opened database '" << filename << "'." << std::endl;

        REPL repl(&db);
        repl.start();
    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
