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
  * [SQL Parser](#sql-parser)
  * [System Catalog and Persistence](#system-catalog-and-persistence)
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
                                │  SQL text
                                ▼
                     Tokenizer → SQL Parser
                                │  Statement (AST)
                                ▼
                   Query Execution Engine  ◄──── System Catalog (page 0)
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

### SQL Parser

Queries are written in a subset of SQL. A **tokenizer** splits the text into tokens, and a hand-written **recursive descent parser** turns them into a `Statement` (the parse tree), with one function per grammar rule:

```text
statement  := create | insert | select  [;]
create     := CREATE TABLE name ( columnDef {, columnDef} )
columnDef  := name ( INT | VARCHAR ( number ) )
insert     := INSERT INTO name VALUES ( value {, value} ) {, ( ... )}
select     := SELECT ( * | name {, name} ) FROM name [WHERE name = value]
value      := number | 'string'
```

Keywords are case-insensitive. Errors are reported clearly, for example `Syntax error: expected FROM but found 'users'`.

---

### System Catalog and Persistence

Page 0 of the database file is the **system catalog**. It stores every table's name, schema, first and last data page, and row count, so the database survives a restart.

* On startup, the catalog is loaded from page 0 (a magic number confirms the file is a MiniDB database).
* B+ Tree indexes are kept in memory and **rebuilt with one sequential scan** per table at startup. This keeps the index always consistent with the data.
* Each insert writes the **data page first and the catalog last**. If the program stops between the two writes, the new row is simply not counted; existing rows are never overwritten.
* The first column of a table is its primary key when it is an `INT`. It is indexed and must be unique.

---

### Interactive REPL

The engine provides an interactive command-line interface that accepts the SQL statements above, one per line.

Supported operations include:

* Creating tables with a custom schema
* Inserting one or more rows
* Sequential table scans
* Column projection (`SELECT name FROM ...`)
* Predicate filtering
* Indexed primary-key lookups

---

## Storage Layout

The database uses a fixed-size page-based storage model.

```text
Database File (.db)

│
├── Page 0   (4096 bytes)   system catalog
├── Page 1   (4096 bytes)   data page
├── Page 2   (4096 bytes)   data page
└── Page N   (4096 bytes)   data page
```

**Page 0 (catalog):**

```text
[ magic "MINIDB" | version | next free page | number of tables |
  table entry 0 | table entry 1 | ... ]

table entry = name, columns (name, type, size),
              first data page, last data page, row count
```

**Data pages:**

```text
[ next page id (4 B) | row 0 | row 1 | ... | row k ]
```

Each data page stores serialized rows of one table according to its schema. A table's pages form a **linked list** through the `next page id` field, so several tables can share one file and grow independently.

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

```sql
SELECT * FROM users WHERE id = 42;
```

the execution flow is:

```text
SELECT * FROM users WHERE id = 42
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
│   ├── Catalog.h
│   ├── Database.h
│   ├── ExecutionEngine.h
│   ├── Expression.h
│   ├── Page.h
│   ├── Parser.h
│   ├── REPL.h
│   ├── Row.h
│   ├── Schema.h
│   ├── StorageManager.h
│   └── Types.h
│
├── src/
│   ├── Catalog.cpp
│   ├── Database.cpp
│   ├── ExecutionEngine.cpp
│   ├── Expression.cpp
│   ├── Parser.cpp
│   ├── REPL.cpp
│   ├── Row.cpp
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
./db_engine            # uses minidb.db
./db_engine mydata.db  # or choose a file
```

This starts the interactive database REPL. The file is created if it does not exist, and reopened with all its tables if it does.

---

## Example Session

```text
db> CREATE TABLE users (id INT, name VARCHAR(32));
Table 'users' created.
db> INSERT INTO users VALUES (1, 'alice'), (2, 'bob');
Inserted 2 rows.
db> SELECT * FROM users;
id | name
1 | alice
2 | bob
(2 rows)
db> EXIT

$ ./db_engine          # restart: data is still there

db> SELECT name FROM users WHERE id = 2;
name
bob
(1 row)
db> INSERT INTO users VALUES (2, 'carol');
Error: Duplicate primary key 2.
```

---

## Time Complexity

| Operation       | Complexity |
| --------------- | ---------- |
| Sequential Scan | O(n)       |
| Indexed Lookup  | O(log n)   |
| B+ Tree Insert  | O(log n)   |
| Startup index rebuild | O(n log n) |

---

## Database Concepts Demonstrated

The project provides hands-on implementations of several fundamental database concepts:

* SQL tokenizer and recursive descent parser
* System catalog (metadata on page 0)
* Durable on-disk persistence across restarts
* Primary-key uniqueness constraint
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
* Delete Executor
* Update Executor
* Join Executor
* Transactions
* Write-Ahead Logging (WAL) for full crash recovery
* Secondary Indexes

---

## Motivation

This project was built to gain a deeper understanding of how modern relational database systems work internally by implementing the core storage, execution, and indexing components from scratch in modern C++.

---
