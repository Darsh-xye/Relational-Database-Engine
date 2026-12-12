#pragma once
#include "Page.h"
#include <string>
#include <fstream>

// The StorageManager handles reading and writing Pages to the physical hard drive.
class StorageManager {
private:
    std::string filename;
    std::fstream fileStream;
    int lockFd = -1; // holds an exclusive lock on the file while it is open

public:
    // Constructor: Opens the file, creates it if it doesn't exist.
    StorageManager(const std::string& dbFilename);

    // Destructor: Closes the file
    ~StorageManager();

    // True if the file has no bytes yet (a brand new database)
    bool isEmpty();

    // Read a specific page from disk into memory
    bool readPage(int pageId, Page& page);

    // Write a page from memory back to disk
    bool writePage(int pageId, const Page& page);
};