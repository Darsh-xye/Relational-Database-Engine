#include "../include/StorageManager.h"
#include <stdexcept>
#include <iostream>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

StorageManager::StorageManager(const std::string& dbFilename) : filename(dbFilename) {
    // Try to open existing file for read/write
    fileStream.open(filename, std::ios::in | std::ios::out | std::ios::binary);
    
    if (!fileStream.is_open()) {
        // If it doesn't exist, create it by opening in out mode first, then closing
        fileStream.clear();
        fileStream.open(filename, std::ios::out | std::ios::binary);
        fileStream.close();
        
        // Reopen in read/write mode
        fileStream.open(filename, std::ios::in | std::ios::out | std::ios::binary);
        if (!fileStream.is_open()) {
            throw std::runtime_error("Failed to open or create database file.");
        }
    }

#ifndef _WIN32
    // Two processes writing the same file would corrupt it, so take an
    // exclusive lock. The OS releases it automatically if the process dies.
    lockFd = ::open(filename.c_str(), O_RDWR);
    if (lockFd < 0 || ::flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
        if (lockFd >= 0) ::close(lockFd);
        throw std::runtime_error("Database file '" + filename + "' is already in use by another process.");
    }
#endif
}

StorageManager::~StorageManager() {
    if (fileStream.is_open()) {
        fileStream.close();
    }
#ifndef _WIN32
    if (lockFd >= 0) ::close(lockFd); // also releases the lock
#endif
}

bool StorageManager::readPage(int pageId, Page& page) {
    // Seek to the correct byte offset on the disk
    fileStream.seekg(pageId * PAGE_SIZE, std::ios::beg);
    
    // Read the bytes into our Page object
    if (fileStream.read(page.data.data(), PAGE_SIZE)) {
        return true;
    }
    // The page does not exist yet (end of file). Clear the stream's error
    // flags, otherwise every later read and write on the file would fail.
    fileStream.clear();
    return false;
}

bool StorageManager::writePage(int pageId, const Page& page) {
    // Seek to the correct byte offset on the disk
    fileStream.seekp(pageId * PAGE_SIZE, std::ios::beg);
    
    // Write the bytes from our Page object to the file
    fileStream.write(page.data.data(), PAGE_SIZE);
    
    // Flush to ensure the OS actually saves it to the hard drive
    fileStream.flush(); 
    return fileStream.good();
}

bool StorageManager::isEmpty() {
    fileStream.seekg(0, std::ios::end);
    bool empty = fileStream.tellg() == 0;
    fileStream.clear();
    return empty;
}
