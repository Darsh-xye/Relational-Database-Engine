"""Measures the constant behind the optimizer's cost model (SEQ_ROW_COST).

For 9 table shapes (20k / 100k / 300k rows x 24 / 72 / 208-byte rows) it times:
  * an index scan, per matching row          (SET SCAN = INDEX, 1% of rows match)
  * a sequential scan, per row in the table  (SET SCAN = SEQ)
and prints their ratio. src/Database.cpp uses the median ratio as SEQ_ROW_COST.

Usage (from the repository root, after building):
    python benchmarks/calibrate_cost_model.py [path/to/db_engine]
"""

import os
import random
import socket
import statistics
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "python"))
import minidb  # noqa: E402

BINARY = sys.argv[1] if len(sys.argv) > 1 else str(REPO / "build" / "db_engine")


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def median_ms(cur, sql, repeat=7):
    times = []
    for _ in range(repeat):
        cur.execute(sql)
        times.append(cur.execution_ms)
    return statistics.median(times)


def measure(n_rows, varchar_size):
    port = free_port()
    db_file = Path(tempfile.mkdtemp()) / "calibrate.db"
    server = subprocess.Popen([BINARY, "--server", "--port", str(port), str(db_file)],
                              stdout=subprocess.DEVNULL)
    try:
        for _ in range(100):
            try:
                urllib.request.urlopen(f"http://127.0.0.1:{port}/health")
                break
            except OSError:
                time.sleep(0.05)
        cur = minidb.connect(host="127.0.0.1", port=port).cursor()
        cur.execute(f"CREATE TABLE t (id INT, s VARCHAR({varchar_size}), v INT)")
        keys = random.Random(1).sample(range(1, 10 * n_rows), n_rows)  # random insertion order
        for i in range(0, n_rows, 1000):
            cur.execute("INSERT INTO t VALUES " + ", ".join(f"({k}, 'x', 1)" for k in keys[i:i + 1000]))
        keys.sort()

        matches = n_rows // 100
        low, high = keys[n_rows // 3], keys[n_rows // 3 + matches - 1]
        cur.execute("SET SCAN = INDEX")
        index_per_row = median_ms(cur, f"SELECT * FROM t WHERE id BETWEEN {low} AND {high}") / matches

        cur.execute("SET SCAN = SEQ")  # narrow range: the scan reads everything, returns little
        seq_per_row = median_ms(cur, f"SELECT * FROM t WHERE id BETWEEN {keys[5]} AND {keys[9]}") / n_rows
        return index_per_row, seq_per_row
    finally:
        server.terminate()
        server.wait()
        os.remove(db_file)


ratios = []
print(f"{'rows':>8} {'row bytes':>10} {'index us/row':>13} {'seq us/row':>11} {'seq/index':>10}")
for n_rows in (20_000, 100_000, 300_000):
    for varchar_size in (16, 64, 200):
        index_ms, seq_ms = measure(n_rows, varchar_size)
        ratios.append(seq_ms / index_ms)
        print(f"{n_rows:>8} {varchar_size + 8:>10} {index_ms * 1000:>13.3f} {seq_ms * 1000:>11.4f} {ratios[-1]:>10.3f}")

print(f"\nSEQ_ROW_COST (median seq/index ratio): {statistics.median(ratios):.3f}"
      f"   (range {min(ratios):.3f} - {max(ratios):.3f})")
