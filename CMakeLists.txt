cmake_minimum_required(VERSION 3.10)
project(CppDatabaseEngine)

# Set C++ standard to C++17
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Add our source files
set(SOURCES
    src/StorageManager.cpp
    src/Row.cpp
    src/ExecutionEngine.cpp
    src/Expression.cpp
    src/REPL.cpp
    src/Catalog.cpp
    src/Parser.cpp
    src/Database.cpp
    src/Server.cpp
    main.cpp
)

# Create an executable
add_executable(db_engine ${SOURCES})

# Include directories so compiler can find our .h files
target_include_directories(db_engine PRIVATE include)

# Single-header libraries (HTTP server and JSON), see third_party/README.md
target_include_directories(db_engine SYSTEM PRIVATE third_party)

# The HTTP server handles requests on worker threads
find_package(Threads REQUIRED)
target_link_libraries(db_engine PRIVATE Threads::Threads)
if(WIN32)
    target_link_libraries(db_engine PRIVATE ws2_32) # Windows sockets
endif()
