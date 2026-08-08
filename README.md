# Lightweight Database Engine

A lightweight **relational database engine built from scratch in C++** to explore the internal architecture of modern database systems.

The project implements **page-based storage, persistent binary serialization, a Volcano-style query execution engine, and B+ Tree indexing**, while emphasizing modular software design, extensibility, and core database internals.

---

## Table of Contents

* [Architecture](#architecture)
* [Features](#features)

  * [Storage Layer](#storage-layer)
  * [Query Execution Engine](#query-execution-engine)
  * [B+ Tree Index](#b-tree-index)
  * [Interactive REPL](#interactive-repl)
* [Storage Layout](#storage-layout)
* [Row Serialization](#row-serialization)
* [Volcano Iterator Model](#volcano-iterator-model)
* [Sequential Scan](#sequential-scan)
* [Indexed Lookup](#indexed-lookup)
* [B+ Tree Structure](#b-tree-structure)
* [Executor Hierarchy](#executor-hierarchy)
* [Project Structure](#project-structure)
* [Build](#build)
* [Run](#run)
* [Example Session](#example-session)
* [Time Complexity](#time-complexity)
* [Database Concepts Demonstrated](#database-concepts-demonstrated)
* [Roadmap](#roadmap)
* [Motivation](#motivation)

---

## Architecture

The database engine is organized into separate storage, execution, and indexing components.

```text
                              REPL
                                │
                                ▼
                   Query Execution Engine
                                │
        ┌───────────────────────┴────────────────────────┐
        ▼                                                ▼
 SeqScanExecutor                                  IndexScanExecutor
        │                                                │
        ▼                                                ▼
 FilterExecutor                                    B+ Tree Index
        │                                                │
        └───────────────────────┬────────────────────────┘
                                ▼
                         Storage Manager
                                │
                                ▼
                       Database File (.db)
```

The REPL interacts with the query execution engine, which uses physical executors to retrieve or modify records. The storage manager provides persistent page-level access to the database file, while indexed queries can use the B+ Tree.

---

## Features

### Storage Layer

The storage subsystem provides a page-oriented persistent storage architecture.

* Fixed-size **4096-byte pages**
* Persistent binary storage
* Binary serialization and deserialization
* Schema-aware row representation
* File-backed **Storage Manager** for reading and writing database pages

---

### Query Execution Engine

The execution engine follows the **Volcano Iterator Model**, where physical operators expose a common:

```cpp
init();
next();
```

interface.

Implemented executors include:

* **SeqScanExecutor** — sequentially scans stored records.
* **InsertExecutor** — inserts records into database pages.
* **FilterExecutor** — evaluates predicates and returns matching tuples.
* **IndexScanExecutor** — performs indexed lookups through the B+ Tree.

The executor hierarchy allows individual operators to be composed into query-processing pipelines.

---

### B+ Tree Index

The project includes a generic:

```cpp
BPlusTree<K, V>
```

implementation.

The index currently supports:

* Insert
* Point Lookup
* Dynamic Node Splitting

The B+ Tree is integrated with the query execution engine through `IndexScanExecutor`, allowing indexed queries to avoid scanning the entire table.

---

### Interactive REPL

The engine provides an interactive command-line interface for working with the database.

Supported operations include:

* Record insertion
* Sequential table scans
* Predicate filtering
* Indexed lookups

---

## Storage Layout

The database uses a fixed-size page-based storage model.

```text
Database File (.db)

│
├── Page 0   (4096 bytes)
├── Page 1   (4096 bytes)
├── Page 2   (4096 bytes)
└── Page N   (4096 bytes)
```

Each page stores serialized rows according to the table schema.

The `StorageManager` is responsible for reading and writing these database pages to the underlying file.

---

## Row Serialization

Rows are serialized into a binary representation before being persisted.

For example:

```text
ID   = 1
Name = Alice
```

with the following schema:

```text
ID   → INT
Name → VARCHAR
```

can be represented as:

```text
┌──────────────┬────────────────────────────┐
│ INT (4 B)    │ VARCHAR (Fixed Length)     │
└──────────────┴────────────────────────────┘
```

Rows are serialized before being written to disk and reconstructed from their binary representation when read.

The schema determines how the serialized fields are interpreted during deserialization.

---

## Volcano Iterator Model

The execution engine uses a **Volcano-style iterator architecture**, where each physical operator produces tuples incrementally.

Every executor follows the common:

```cpp
init();
next();
```

interface.

A typical execution pipeline looks like:

```text
FilterExecutor
        │ next()
        ▼
SeqScanExecutor
        │ next()
        ▼
StorageManager
        │ readPage()
        ▼
Database File
```

Each executor produces **one tuple at a time**, allowing physical operators to be composed into execution pipelines.

For example, `FilterExecutor` can consume tuples produced by `SeqScanExecutor` and return only those satisfying a predicate.

---

## Sequential Scan

A sequential scan visits the database pages in order and examines their stored rows.

```text
Start
  │
  ▼
Read Page 0
  │
  ▼
Scan all rows
  │
  ▼
Read Page 1
  │
  ▼
Scan all rows
  │
  ▼
...
  │
  ▼
End
```

For `n` stored records, a sequential scan requires:

```text
O(n)
```

time.

---

## Indexed Lookup

For an indexed query such as:

```text
SELECT WHERE id = 42
```

the execution flow is:

```text
SELECT WHERE id = 42
        │
        ▼
IndexScanExecutor
        │
        ▼
B+ Tree Search
        │
        ▼
Matching Row
        │
        ▼
Return Result
```

Instead of scanning every stored row, the B+ Tree directs the search toward the relevant key.

This provides logarithmic lookup complexity:

```text
O(log n)
```

---

## B+ Tree Structure

A simplified B+ Tree structure can be represented as:

```text
                    [10 | 20]
                   /    |    \
                  /     |     \
         [1 5 8] [12 15] [22 30 35]
             │        │        │
             └────────┴────────┘
            Linked Leaf Nodes
```

Internal nodes contain separator keys that guide searches toward the appropriate child.

The leaf nodes contain the indexed entries and are linked together, enabling efficient traversal across neighboring keys.

### Supported Operations

The current B+ Tree implementation provides:

* Insertion
* Point lookup
* Dynamic node splitting

Both insertion and point lookup have:

```text
O(log n)
```

time complexity.

---

## Executor Hierarchy

The physical execution layer is structured around an abstract executor interface:

```text
AbstractExecutor
        │
        ├── SeqScanExecutor
        ├── InsertExecutor
        ├── FilterExecutor
        └── IndexScanExecutor
```

Every executor implements:

```cpp
init();
next();
```

This common interface makes the execution engine modular and allows additional physical operators to be added without modifying the overall execution framework.

---

## Project Structure

```text
Database-Engine/
│
├── include/
│   ├── BPlusTree.h
│   ├── ExecutionEngine.h
│   ├── Expression.h
│   ├── Page.h
│   ├── REPL.h
│   ├── Row.h
│   ├── Schema.h
│   ├── StorageManager.h
│   └── Types.h
│
├── src/
│   ├── ExecutionEngine.cpp
│   ├── Expression.cpp
│   ├── REPL.cpp
│   ├── Row.cpp
│   ├── Schema.cpp
│   └── StorageManager.cpp
│
├── main.cpp
└── CMakeLists.txt
```

---

## Build

### Requirements

* C++ compatible compiler
* CMake 3.10+

Clone the repository:

```bash
git clone https://github.com/priyanshu10082/Database-Engine.git

cd Database-Engine
```

Create a build directory and compile:

```bash
mkdir build
cd build

cmake ..
cmake --build .
```

---

## Run

After building the project:

```bash
./db_engine
```

This starts the interactive database REPL.

---

## Example Session

```text
> INSERT 1 Alice
Row inserted successfully.

> SELECT
1 Alice

> SELECT WHERE id = 1
1 Alice
```

---

## Time Complexity

| Operation       | Complexity |
| --------------- | ---------- |
| Sequential Scan | O(n)       |
| Indexed Lookup  | O(log n)   |
| B+ Tree Insert  | O(log n)   |

---

## Database Concepts Demonstrated

The project provides hands-on implementations of several fundamental database concepts:

* Page-based storage architecture
* Fixed-size database pages
* Binary serialization
* Persistent storage
* Storage Manager
* Volcano Iterator Model
* Runtime polymorphism
* Abstract executors
* Sequential Scan
* Predicate filtering
* B+ Tree indexing
* Indexed lookup
* Dynamic B+ Tree node splitting
* Modular query execution
* REPL-based database interaction

---

## Roadmap

Planned improvements include:

* Buffer Pool Manager
* Slotted Pages
* SQL Parser
* Delete Executor
* Update Executor
* Join Executor
* Transactions
* Write-Ahead Logging (WAL)
* Secondary Indexes

---

## Motivation

This project was built to gain a deeper understanding of how modern relational database systems work internally by implementing the core storage, execution, and indexing components from scratch in modern C++.

---
