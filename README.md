# Lightweight Database Engine

[![CI](https://github.com/Darsh-xye/Relational-Database-Engine/actions/workflows/ci.yml/badge.svg)](https://github.com/Darsh-xye/Relational-Database-Engine/actions/workflows/ci.yml)

A lightweight **relational database engine built from scratch in C++** to explore the internal architecture of modern database systems.

The project implements **page-based storage, persistent binary serialization, a SQL parser, a Volcano-style query execution engine, B+ Tree indexing with range scans, and a cost-based query optimizer driven by histogram statistics**, while emphasizing modular software design, extensibility, and core database internals.

---

## Table of Contents

* [Architecture](#architecture)
* [Features](#features)

  * [Storage Layer](#storage-layer)
  * [Query Execution Engine](#query-execution-engine)
  * [B+ Tree Index](#b-tree-index)
  * [Cost-Based Query Optimizer](#cost-based-query-optimizer)
  * [SQL Parser](#sql-parser)
  * [System Catalog and Persistence](#system-catalog-and-persistence)
  * [Interactive REPL](#interactive-repl)
  * [HTTP Server](#http-server)
  * [Python Driver, SQLAlchemy and pandas](#python-driver-sqlalchemy-and-pandas)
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
* [Run with Docker](#run-with-docker)
* [Testing and CI](#testing-and-ci)
* [Benchmark](#benchmark)
* [Example Session](#example-session)
* [Time Complexity](#time-complexity)
* [Database Concepts Demonstrated](#database-concepts-demonstrated)
* [Roadmap](#roadmap)
* [Motivation](#motivation)

---

## Architecture

The database engine is organized into separate storage, execution, and indexing components.

```text
                                     pandas / SQLAlchemy
                                               │  minidb:// dialect
                                               ▼
                                     Python driver (DB-API 2.0)
                                               │  HTTP + JSON
          REPL (terminal)              HTTP Server (POST /query)
                │                                │
                └───────────────┬────────────────┘
                                │  SQL text
                                ▼
                     Tokenizer → SQL Parser
                                │  Statement (AST)
                                ▼
              Cost-Based Optimizer  ◄──── Histogram statistics
                                │  chosen plan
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

The REPL and the HTTP server both send SQL to the same engine. The optimizer chooses a plan, and the query execution engine which runs it with physical executors that retrieve or modify records. The storage manager provides persistent page-level access to the database file, while indexed queries can use the B+ Tree.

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
* **Range Scans** (find the first leaf, then follow the linked leaves)
* Dynamic Node Splitting

The index maps each primary key to a **RecordId**, the row's location on disk (`page id`, `slot`), rather than storing a copy of the row. `IndexScanExecutor` uses it to answer both point lookups (`id = 42`) and range queries (`id BETWEEN 10 AND 20`, `id > 100`) without scanning the entire table.

---

### Cost-Based Query Optimizer

When a query filters on the primary key, the engine can read the table in two ways:

| Plan | How it works | Cost |
| --- | --- | --- |
| **IndexScan** | Walk the B+ Tree range, fetch each row by its RecordId (one page read per row) | **1** per matching row |
| **SeqScan** + Filter | Read every page in order, check every row | **0.03** per row in the table |

An index scan wins for a narrow range, but for a wide range it costs more than reading the table in order. To choose, the optimizer needs to know how many rows will match **before** running the query, which is called **cardinality estimation**.

It uses an **equi-width histogram** on the primary key: the key range is split into 64 equal buckets, each counting its rows. The estimate for a range adds up the overlapping buckets, assuming values are spread evenly inside a bucket.

```text
1. Conditions on the key   →  one range [low, high]      (id > 10 AND id <= 50 → [11, 50])
2. Histogram               →  estimated matching rows    (selectivity × row count)
3. Cost model              →  index cost = estimated rows,  seq cost = 0.03 × table rows
4. Pick the cheaper plan   →  remaining conditions become a Filter on top
```

* The histogram is built from the index's sorted leaves at startup, and rebuilt when the table has grown by 20% or more (estimates are scaled up in between).
* `EXPLAIN SELECT ...` shows the chosen plan, the estimated rows and both costs.
* `SET SCAN = INDEX | SEQ | AUTO` forces a plan (like PostgreSQL's `enable_seqscan`); it is used to benchmark both plans.

**Calibrated by measurement.** The first cost model counted page reads (index: 1 per matching row, scan: 1 per page), so it switched to a scan once about 0.6% of rows matched. The [benchmark](#benchmark) showed the real crossover is much later: index fetches are cheap because the operating system caches pages, while a scan also decodes and checks all ~170 rows on every page. [`benchmarks/calibrate_cost_model.py`](benchmarks/calibrate_cost_model.py) measures both costs **per row** over 9 table shapes (20k–300k rows, 24–208-byte rows). The ratio was stable at about **0.03** (median 2.7%–3.1% across runs), so the optimizer now switches at about 3% selectivity, and picks the faster plan at **9 of 9** range sizes in the benchmark (up from 7 of 9).

```text
db> EXPLAIN SELECT * FROM big WHERE id BETWEEN 5000 AND 5100;
plan
IndexScan on big (id >= 5000 AND id <= 5100)
Estimated rows: 10 of 100000
Cost (1 = one row fetched through the index): index scan = 10, sequential scan = 3000

db> EXPLAIN SELECT * FROM big WHERE id > 100000;
plan
SeqScan on big
Filter: id > 100000
Estimated rows: 90100 of 100000
Cost (1 = one row fetched through the index): index scan = 90100, sequential scan = 3000
```

**Limitations:** estimates are least accurate for very narrow ranges, because of the even-spread assumption inside a bucket. The cost constant was measured on one machine; like PostgreSQL's cost settings, it may need re-measuring elsewhere.

---

### SQL Parser

Queries are written in a subset of SQL. A **tokenizer** splits the text into tokens, and a hand-written **recursive descent parser** turns them into a `Statement` (the parse tree), with one function per grammar rule:

```text
statement  := create | insert | select | SHOW TABLES | DESCRIBE name  [;]
create     := CREATE TABLE name ( columnDef {, columnDef} )
columnDef  := name ( INT | VARCHAR ( number ) )
insert     := INSERT INTO name VALUES ( value {, value} ) {, ( ... )}
select     := [EXPLAIN] SELECT ( * | column {, column} ) FROM name [WHERE condition {AND condition}]
condition  := column op value | column BETWEEN value AND value
column     := name | table.name
op         := = | < | <= | > | >=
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
* Predicate filtering with `=`, `<`, `<=`, `>`, `>=`, `BETWEEN` and `AND`
* `SHOW TABLES` and `DESCRIBE <table>`
* Indexed primary-key lookups and range scans
* `EXPLAIN` to show the optimizer's chosen plan

---

### HTTP Server

With `--server`, the engine runs as a network service instead of a REPL, so any program can send it SQL.

| Endpoint | Request | Response |
| --- | --- | --- |
| `GET /health` | | `{"status": "ok"}` |
| `POST /query` | `{"sql": "SELECT ..."}` | `{"columns": [...], "types": [...], "rows": [[...]], "message": "...", "execution_ms": 0.05}` |

Errors (bad SQL, unknown table, invalid JSON) return HTTP `400` with `{"error": "..."}`. `execution_ms` is the engine's own time (parse, plan, execute), without HTTP and JSON; the Python driver exposes it as `cursor.execution_ms`.

```bash
./db_engine --server --port 5433 mydata.db

curl -X POST localhost:5433/query -d '{"sql": "SELECT * FROM users WHERE id = 1"}'
# {"columns":["id","name"],"execution_ms":0.011,"message":"(1 row)","rows":[[1,"alice"]],"types":["INT","VARCHAR"]}
```

* **Concurrency:** requests are accepted on a thread pool, and a mutex lets one statement run at a time, so concurrent clients never corrupt data.
* **Safe file access:** the database file is locked while open, so a second process (another server or a REPL) cannot write to it at the same time.
* **Graceful shutdown:** `Ctrl+C` or `SIGTERM` (sent by `docker stop`) stops the server cleanly.
* Built with [cpp-httplib](https://github.com/yhirose/cpp-httplib) and [nlohmann/json](https://github.com/nlohmann/json) (single-header libraries in `third_party/`).

---

### Python Driver, SQLAlchemy and pandas

The `python/` folder is an installable package, `minidb`, with:

* a **DB-API 2.0 (PEP 249) driver**, the standard interface Python database libraries follow (`connect`, `cursor`, `execute`, `fetchall`, standard exception classes). It uses only the standard library.
* a **SQLAlchemy dialect**, registered as `minidb://`, so SQLAlchemy and pandas can use MiniDB like any other database.

```bash
pip install -e "python[pandas]"
```

```python
import minidb

conn = minidb.connect(host="localhost", port=5433)
cur = conn.cursor()
cur.executemany("INSERT INTO users VALUES (?, ?)", [(3, "carol"), (4, "dave")])
cur.execute("SELECT * FROM users WHERE id BETWEEN ? AND ?", (1, 10))
print(cur.fetchall())
```

```python
import pandas as pd
from sqlalchemy import create_engine, text

engine = create_engine("minidb://localhost:5433")

df = pd.read_sql("SELECT * FROM users WHERE id > 10", engine)
df = pd.read_sql(text("SELECT * FROM users WHERE name = :name"), engine, params={"name": "bob"})
df = pd.read_sql_table("users", engine)
```

| Feature | How it works |
| --- | --- |
| Parameters (`?`) | Replaced with escaped SQL literals by the driver |
| Errors | Mapped to PEP 249 classes: `IntegrityError` (duplicate key), `DataError` (bad value), `ProgrammingError` (bad SQL), `OperationalError` (server unreachable) |
| Table reflection (`inspect(engine)`, `read_sql_table`) | Built on `SHOW TABLES` and `DESCRIBE <table>` |
| SQLAlchemy `select()` | Supported for single-table queries (`users.id` style names are accepted) |

**Limitations:** MiniDB has no transactions (every statement is saved immediately), so `commit()` and `rollback()` do nothing. It has no NULLs, so parameters must be `int` or `str`. Tables are created with SQL (`CREATE TABLE`), not with `metadata.create_all()` or `DataFrame.to_sql()`.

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
SELECT * FROM users WHERE id BETWEEN 40 AND 45;
```

the execution flow is:

```text
SELECT * FROM users WHERE id BETWEEN 40 AND 45
        │
        ▼
Optimizer picks IndexScan (estimated rows < pages in table)
        │
        ▼
B+ Tree: find the leaf containing 40
        │
        ▼
Walk linked leaves until key > 45
        │
        ▼
For each key: RecordId → read page → deserialize row
        │
        ▼
Return Result
```

Instead of scanning every stored row, the B+ Tree directs the search toward the relevant key. A point lookup (`id = 42`) is the range `[42, 42]`.

Finding the start of the range takes **O(log n)**, and returning `k` matching rows takes **O(k)** more.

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

The leaf nodes contain the indexed entries (key → RecordId) and are linked together, which is what makes range scans efficient.

### Supported Operations

The current B+ Tree implementation provides:

* Insertion
* Point lookup
* Range scan
* Dynamic node splitting

During insertion, the path from the root to the leaf is remembered, so a split finds its parent node directly instead of searching the tree.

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
│   ├── Histogram.h
│   ├── Page.h
│   ├── Parser.h
│   ├── REPL.h
│   ├── Row.h
│   ├── Schema.h
│   ├── Server.h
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
│   ├── Server.cpp
│   └── StorageManager.cpp
│
├── third_party/        (cpp-httplib, nlohmann/json)
│
├── tests/
│   └── cpp/            (GoogleTest unit tests)
│
├── .github/workflows/
│   └── ci.yml          (GitHub Actions)
│
├── notebooks/
│   ├── quickstart.ipynb
│   ├── benchmark.ipynb
│   └── figures/        (benchmark charts)
│
├── benchmarks/
│   └── calibrate_cost_model.py
│
├── docker/
│   └── jupyter.Dockerfile
├── Dockerfile          (MiniDB server, multi-stage)
├── docker-compose.yml  (server + Jupyter)
│
├── python/             (pip package "minidb")
│   ├── minidb/__init__.py            DB-API 2.0 driver
│   ├── minidb/sqlalchemy_dialect.py  SQLAlchemy dialect
│   ├── tests/                        pytest suite
│   └── pyproject.toml
│
├── main.cpp
└── CMakeLists.txt
```

---

## Build

### Requirements

* C++17 compiler (GCC, Clang or MSVC)
* CMake 3.10+

No other dependencies: the HTTP and JSON libraries are included in `third_party/`. The unit tests use GoogleTest, which CMake downloads the first time (skip the tests with `-DBUILD_TESTING=OFF`).

Clone the repository:

```bash
git clone https://github.com/Darsh-xye/Relational-Database-Engine.git

cd Relational-Database-Engine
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
./db_engine            # REPL, uses minidb.db
./db_engine mydata.db  # REPL, choose a file

./db_engine --server                                   # HTTP server on 127.0.0.1:5433
./db_engine --server --host 0.0.0.0 --port 8080 my.db  # listen on all interfaces
```

The file is created if it does not exist, and reopened with all its tables if it does.

---

## Run with Docker

The quickest way to try MiniDB: one command starts the database server and a Jupyter notebook that is already connected to it.

```bash
docker compose up --build
```

| Service | URL | What it is |
| --- | --- | --- |
| `minidb` | `localhost:5433` | MiniDB HTTP server |
| `jupyter` | http://localhost:8888 (token: `minidb`) | JupyterLab with pandas, SQLAlchemy and the `minidb` driver |

Open `quickstart.ipynb` in Jupyter: it loads sample data, queries it with `pd.read_sql`, plots it, and shows the optimizer's plans. `benchmark.ipynb` reproduces the [benchmark](#benchmark) (about a minute).

How it is set up:

* **Multi-stage build** (`Dockerfile`): the first stage compiles with g++ and CMake, the second stage contains only the binary, so the compiler is not shipped (image about 127 MB, mostly the Ubuntu base).
* **Named volume** `minidb-data` holds the database file, so data survives `docker compose down` and container rebuilds (`docker compose down -v` deletes it).
* **Health check** calls `GET /health`; Jupyter only starts once the database is healthy.
* **Non-root user** inside the container, and ports bound to `127.0.0.1` so they are only reachable from your own computer.
* **Fast, clean shutdown:** the server handles `SIGTERM`, so `docker stop` takes well under a second.

Run only the database:

```bash
docker build -t minidb .
docker run -d -p 127.0.0.1:5433:5433 -v minidb-data:/data minidb
```

> On Linux, the Jupyter container runs as user id 1000. If your user id is different, notebooks you save in `notebooks/` may need `sudo chown`.

---

## Testing and CI

**C++ unit tests** ([GoogleTest](https://github.com/google/googletest), `tests/cpp/`): the tokenizer and parser, the B+ Tree (thousands of shuffled inserts, sorted leaf order), the histogram estimates, and the database end to end: persistence across reopen, tables spanning many pages, constraint errors, file locking, the optimizer's plan choice, and 200 random range queries checked against a brute-force answer.

```bash
cmake -S . -B build && cmake --build build
ctest --test-dir build --output-on-failure
```

**Python tests** ([pytest](https://pytest.org), `python/tests/`): start a real server on a free port, then test the DB-API driver (parameters, fetch methods, error classes), the SQLAlchemy dialect (queries, reflection, `select()`) and pandas (`read_sql`, `read_sql_table`).

```bash
pip install -e "python[test]"
pytest python/tests
```

**GitHub Actions** (`.github/workflows/ci.yml`) runs on every push and pull request:

1. **Build and test:** compile, run the C++ tests, then the Python tests against the compiled server.
2. **Docker image** (only if the tests pass): build the image, smoke-test it (start it, wait for the health check, run SQL over HTTP, stop it), and build the Jupyter image.
3. **Publish** (pushes to `main` only): push the image to GitHub Container Registry as `ghcr.io/darsh-xye/minidb:latest`.

```bash
docker pull ghcr.io/darsh-xye/minidb:latest
```

---

## Benchmark

[`notebooks/benchmark.ipynb`](notebooks/benchmark.ipynb) measures MiniDB on 100,000 rows (unique random keys, inserted in random order) and compares it with SQLite. Run it in the Docker Compose Jupyter, or locally against `./db_engine --server`.

### Index scan vs. sequential scan

Both plans forced with `SET SCAN`, timed inside the engine (`execution_ms`):

![Index scan vs sequential scan](notebooks/figures/index_vs_seqscan.png)

| Matching rows | Index scan | Sequential scan | Optimizer's choice |
| --- | --- | --- | --- |
| 10 (0.01%) | 0.05 ms | 5.8 ms | IndexScan ✅ |
| 1,000 (1%) | 1.0 ms | 3.9 ms | IndexScan ✅ |
| 3,000 (3%) | 3.2 ms | 4.5 ms | IndexScan ✅ |
| 10,000 (10%) | 14.8 ms | 7.5 ms | SeqScan ✅ |
| 100,000 (100%) | 102 ms | 12.5 ms | SeqScan ✅ |

The optimizer picks the faster plan at all 9 range sizes measured. Choosing matters: for 10 matching rows the index is about **120× faster** than a scan, and for the whole table the scan is about **8× faster** than the index.

### Cardinality estimation

![Histogram estimates vs actual row counts](notebooks/figures/estimation_accuracy.png)

| Actual matching rows | Median error of the histogram estimate |
| --- | --- |
| 0–10 | 43.9% |
| 11–100 | 10.5% |
| 101–1,000 | 3.3% |
| 1,001–10,000 | 0.4% |
| 10,001+ | 0.1% |

Large errors only happen where they barely matter: for a handful of rows, the index is the right plan either way.

### Compared with SQLite

Measured as a Python program sees it (run the query and fetch all rows):

![MiniDB vs SQLite](notebooks/figures/minidb_vs_sqlite.png)

SQLite is **2–68× faster (median 4×)**. That is expected: SQLite runs inside the Python process, has a page cache and stores rows in key order, while every MiniDB query is an HTTP request with a JSON response. Inside the engine, a MiniDB primary-key lookup takes about **0.01 ms**. Bulk loading 100,000 rows takes about 0.5 s in MiniDB's engine (two flushed page writes per row) vs. 0.16 s in SQLite.

> Numbers are from one run on a Linux cloud VM; absolute times vary by machine, the shapes of the curves do not.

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
db> SELECT * FROM users WHERE id >= 2 AND name = 'bob';
id | name
2 | bob
(1 row)
db> EXPLAIN SELECT * FROM users WHERE id >= 2 AND name = 'bob';
plan
SeqScan on users
Filter: id >= 2 AND name = 'bob'
Estimated rows: 1.0 of 2
Cost (1 = one row fetched through the index): index scan = 1.0, sequential scan = 0.1
```

---

## Time Complexity

| Operation       | Complexity |
| --------------- | ---------- |
| Sequential Scan | O(n)       |
| Indexed Lookup  | O(log n)   |
| Index Range Scan (k matches) | O(log n + k) |
| Histogram estimate | O(buckets) |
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
* Indexed lookup and range scans
* Record IDs (index entries point to rows on disk)
* Cost-based query optimization
* Cardinality estimation with equi-width histograms
* EXPLAIN query plans
* Cost model calibrated from measurements
* Performance benchmarking and data visualization (pandas, matplotlib)
* Dynamic B+ Tree node splitting
* Modular query execution
* REPL-based database interaction
* Client-server architecture (HTTP + JSON API)
* Thread-safe request handling with a mutex
* Exclusive file locking
* Graceful shutdown on SIGTERM
* DB-API 2.0 (PEP 249) driver
* SQLAlchemy dialect and schema reflection
* pandas integration (`read_sql`, `read_sql_table`)
* Containerization: multi-stage Docker build, Docker Compose, volumes, health checks
* Unit and integration testing (GoogleTest, pytest)
* CI/CD with GitHub Actions and GitHub Container Registry

---

## Roadmap

Planned improvements include:

* Buffer Pool Manager
* Histograms on non-key columns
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
