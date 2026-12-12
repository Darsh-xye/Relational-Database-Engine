"""Starts a real MiniDB server for the tests.

The server binary is taken from $MINIDB_BINARY, or build/db_engine in the
repository. Each test module gets its own server and empty database file.
"""

import os
import socket
import subprocess
import time
import urllib.request
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]


def _free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@pytest.fixture(scope="module")
def server(tmp_path_factory):
    binary = os.environ.get("MINIDB_BINARY", str(REPO_ROOT / "build" / "db_engine"))
    if not Path(binary).exists():
        pytest.fail(f"MiniDB binary not found at {binary}; build it or set MINIDB_BINARY")

    port = _free_port()
    db_file = tmp_path_factory.mktemp("db") / "test.db"
    process = subprocess.Popen([binary, "--server", "--port", str(port), str(db_file)],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(100):
        try:
            urllib.request.urlopen(f"http://127.0.0.1:{port}/health", timeout=1)
            break
        except OSError:
            time.sleep(0.05)
    else:
        process.kill()
        pytest.fail("MiniDB server did not start")

    yield {"host": "127.0.0.1", "port": port}

    process.terminate()
    process.wait(timeout=10)
