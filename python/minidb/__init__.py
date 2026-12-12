"""MiniDB Python driver, following the DB-API 2.0 standard (PEP 249).

    import minidb

    conn = minidb.connect(host="localhost", port=5433)
    cur = conn.cursor()
    cur.execute("SELECT * FROM users WHERE id > ?", (10,))
    print(cur.fetchall())

The driver sends each SQL statement to the MiniDB server (POST /query)
and turns the JSON response into Python rows. It only uses the standard
library.
"""

import json
import urllib.error
import urllib.request

__all__ = [
    "connect", "Connection", "Cursor",
    "Warning", "Error", "InterfaceError", "DatabaseError", "DataError",
    "OperationalError", "IntegrityError", "InternalError",
    "ProgrammingError", "NotSupportedError",
    "STRING", "NUMBER",
]

# ---------- Module globals required by PEP 249 ----------

apilevel = "2.0"
threadsafety = 1        # threads may share the module, but not connections
paramstyle = "qmark"    # parameters are written as ?  e.g. WHERE id = ?


# ---------- Exceptions required by PEP 249 ----------

class Warning(Exception):  # noqa: A001 (name required by PEP 249)
    pass


class Error(Exception):
    pass


class InterfaceError(Error):
    """Problem with the driver itself, e.g. using a closed cursor."""


class DatabaseError(Error):
    """Problem reported by the database."""


class DataError(DatabaseError):
    """Bad value, e.g. wrong type or string too long."""


class OperationalError(DatabaseError):
    """Cannot reach the server."""


class IntegrityError(DatabaseError):
    """Constraint violated, e.g. duplicate primary key."""


class InternalError(DatabaseError):
    pass


class ProgrammingError(DatabaseError):
    """Bad SQL, unknown table or column, wrong number of parameters."""


class NotSupportedError(DatabaseError):
    pass


def _error_for(message):
    """Pick the PEP 249 exception class that matches a server error message."""
    if "Duplicate primary key" in message:
        return IntegrityError(message)
    if "Wrong type" in message or "too long" in message or "out of range" in message:
        return DataError(message)
    return ProgrammingError(message)


# ---------- Type objects (used in cursor.description) ----------

class _DBAPITypeObject:
    def __init__(self, *values):
        self.values = values

    def __eq__(self, other):
        return other in self.values

    def __hash__(self):
        return hash(self.values)


STRING = _DBAPITypeObject("VARCHAR")
NUMBER = _DBAPITypeObject("INT")


# ---------- Parameters ----------

def _to_sql_literal(value):
    if isinstance(value, bool) or value is None:
        raise NotSupportedError(f"MiniDB only supports int and str parameters, got {value!r}")
    if isinstance(value, int):
        return str(value)
    if isinstance(value, str):
        return "'" + value.replace("'", "''") + "'"
    raise NotSupportedError(f"MiniDB only supports int and str parameters, got {type(value).__name__}")


def _bind_parameters(sql, params):
    """Replace each ? with a SQL literal. A ? inside a 'string' is left alone."""
    params = list(params or ())
    parts = []
    in_string = False
    used = 0
    for ch in sql:
        if ch == "'":
            in_string = not in_string  # '' (escaped quote) toggles twice: still correct
        if ch == "?" and not in_string:
            if used >= len(params):
                raise ProgrammingError("Not enough parameters for the SQL statement")
            parts.append(_to_sql_literal(params[used]))
            used += 1
        else:
            parts.append(ch)
    if used != len(params):
        raise ProgrammingError(f"SQL statement uses {used} parameters, but {len(params)} were given")
    return "".join(parts)


# ---------- Connection and Cursor ----------

def connect(host="localhost", port=5433, timeout=30):
    """Open a connection to a MiniDB server and check that it is reachable."""
    return Connection(host, port, timeout)


class Connection:
    def __init__(self, host, port, timeout):
        self.url = f"http://{host}:{port}"
        self.timeout = timeout
        self.closed = False
        self._request("GET", "/health")  # fail early if the server is not running

    def _request(self, method, path, body=None):
        data = json.dumps(body).encode() if body is not None else None
        request = urllib.request.Request(self.url + path, data=data, method=method,
                                         headers={"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=self.timeout) as response:
                return json.loads(response.read())
        except urllib.error.HTTPError as e:
            # The server answers 400 with {"error": "..."} for bad queries
            try:
                message = json.loads(e.read())["error"]
            except (ValueError, KeyError):
                raise OperationalError(f"HTTP {e.code} from {self.url}") from None
            raise _error_for(message) from None
        except (urllib.error.URLError, OSError) as e:
            raise OperationalError(f"Cannot reach MiniDB server at {self.url}: {e}") from None

    def _run(self, sql):
        if self.closed:
            raise InterfaceError("Connection is closed")
        return self._request("POST", "/query", {"sql": sql})

    def cursor(self):
        if self.closed:
            raise InterfaceError("Connection is closed")
        return Cursor(self)

    # MiniDB has no transactions: every statement is saved as soon as it
    # runs (autocommit). commit() and rollback() are therefore no-ops.
    def commit(self):
        pass

    def rollback(self):
        pass

    def close(self):
        self.closed = True

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


class Cursor:
    arraysize = 1

    def __init__(self, connection):
        self.connection = connection
        self.description = None   # one 7-item tuple per result column
        self.rowcount = -1
        self.lastrowid = None
        self.execution_ms = None  # MiniDB extension: engine time reported by the server
        self._rows = []
        self._position = 0
        self.closed = False

    def execute(self, operation, parameters=None):
        if self.closed:
            raise InterfaceError("Cursor is closed")

        result = self.connection._run(_bind_parameters(operation, parameters))

        self.execution_ms = result.get("execution_ms")
        self._rows = [tuple(row) for row in result["rows"]]
        self._position = 0
        if result["columns"]:
            # (name, type_code, display_size, internal_size, precision, scale, null_ok)
            self.description = [(name, type_code, None, None, None, None, False)
                                for name, type_code in zip(result["columns"], result["types"])]
            self.rowcount = len(self._rows)
        else:
            self.description = None
            message = result["message"]  # e.g. "Inserted 3 rows."
            self.rowcount = int(message.split()[1]) if message.startswith("Inserted") else -1
        return self

    def executemany(self, operation, seq_of_parameters):
        total = 0
        for parameters in seq_of_parameters:
            self.execute(operation, parameters)
            total += max(self.rowcount, 0)
        self.rowcount = total

    def fetchone(self):
        self._check_result()
        if self._position >= len(self._rows):
            return None
        row = self._rows[self._position]
        self._position += 1
        return row

    def fetchmany(self, size=None):
        self._check_result()
        size = self.arraysize if size is None else size
        rows = self._rows[self._position:self._position + size]
        self._position += len(rows)
        return rows

    def fetchall(self):
        self._check_result()
        rows = self._rows[self._position:]
        self._position = len(self._rows)
        return rows

    def _check_result(self):
        if self.closed:
            raise InterfaceError("Cursor is closed")
        if self.description is None:
            raise ProgrammingError("The last statement did not return rows")

    def setinputsizes(self, sizes):
        pass

    def setoutputsize(self, size, column=None):
        pass

    def close(self):
        self.closed = True

    def __iter__(self):
        return iter(self.fetchone, None)
