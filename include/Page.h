#pragma once
#include <array>
#include <cstdint>
#include <cstring>

// A Page is a fixed-size block of memory.
// This is the smallest unit of data we read from or write to the hard drive.
constexpr size_t PAGE_SIZE = 4096; // 4 KB pages are standard

// Page 0 of every database file is the header page (the catalog).
// Every other page is a data page that stores rows of one table.
constexpr uint32_t HEADER_PAGE_ID = 0;

// Data page layout:
//   [ next page id (4 bytes) | row 0 | row 1 | ... ]
// The pages of a table form a linked list. A next page id of 0 means
// "no next page" (page 0 is the header, so it is never a data page).
constexpr size_t DATA_PAGE_HEADER_SIZE = sizeof(uint32_t);
constexpr uint32_t NO_NEXT_PAGE = 0;

// Where a row lives on disk: which data page, and which slot in that page.
// The B+ Tree index maps a key to a RecordId instead of storing the row.
struct RecordId {
    uint32_t pageId = NO_NEXT_PAGE;
    uint32_t slot = 0;
};

class Page {
public:
    // The raw bytes of the page
    std::array<char, PAGE_SIZE> data;

    Page() {
        data.fill(0); // Initialize the page with zeros
    }

    // --- Data page helpers ---
    uint32_t getNextPageId() const {
        uint32_t id;
        std::memcpy(&id, data.data(), sizeof(id));
        return id;
    }

    void setNextPageId(uint32_t id) {
        std::memcpy(data.data(), &id, sizeof(id));
    }

    // Where the rows start (just after the page header)
    char* rowData() { return data.data() + DATA_PAGE_HEADER_SIZE; }
    const char* rowData() const { return data.data() + DATA_PAGE_HEADER_SIZE; }
};
