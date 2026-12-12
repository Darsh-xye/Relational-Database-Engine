cmake_minimum_required(VERSION 3.14)
project(CppDatabaseEngine)

# Set C++ standard to C++17
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# ---------- Engine library (everything except main) ----------
# Shared by the db_engine program and the unit tests.
add_library(minidb_core STATIC
    src/StorageManager.cpp
    src/Row.cpp
    src/ExecutionEngine.cpp
    src/Expression.cpp
    src/REPL.cpp
    src/Catalog.cpp
    src/Parser.cpp
    src/Database.cpp
    src/Server.cpp
)

# Include directories so compiler can find our .h files
target_include_directories(minidb_core PUBLIC include)

# Single-header libraries (HTTP server and JSON), see third_party/README.md
target_include_directories(minidb_core SYSTEM PRIVATE third_party)

# The HTTP server handles requests on worker threads
find_package(Threads REQUIRED)
target_link_libraries(minidb_core PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(minidb_core PUBLIC ws2_32) # Windows sockets
endif()

# ---------- Program ----------
add_executable(db_engine main.cpp)
target_link_libraries(db_engine PRIVATE minidb_core)

# ---------- Unit tests (GoogleTest) ----------
# On by default; turn off with -DBUILD_TESTING=OFF (the Docker build does).
include(CTest)
if(BUILD_TESTING)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.17.0
        GIT_SHALLOW    TRUE
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE) # needed on Windows
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(minidb_tests
        tests/cpp/test_parser.cpp
        tests/cpp/test_bplustree.cpp
        tests/cpp/test_histogram.cpp
        tests/cpp/test_database.cpp
    )
    target_link_libraries(minidb_tests PRIVATE minidb_core GTest::gtest_main)

    include(GoogleTest)
    gtest_discover_tests(minidb_tests)
endif()
