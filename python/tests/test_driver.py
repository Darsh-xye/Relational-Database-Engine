"""Tests for the DB-API 2.0 driver."""

import pytest

import minidb
from minidb import _bind_parameters


# ---------- Parameter binding (no server needed) ----------

def test_binds_ints_and_strings():
    assert _bind_parameters("SELECT * FROM t WHERE id = ? AND name = ?", (5, "bob")) == \
        "SELECT * FROM t WHERE id = 5 AND name = 'bob'"


def test_escapes_quotes_in_strings():
    assert _bind_parameters("INSERT INTO t VALUES (?)", ("O'Brien",)) == "INSERT INTO t VALUES ('O''Brien')"


def test_question_mark_inside_a_string_literal_is_not_a_parameter():
    assert _bind_parameters("SELECT * FROM t WHERE name = 'why?' AND id = ?", (1,)) == \
        "SELECT * FROM t WHERE name = 'why?' AND id = 1"


@pytest.mark.parametrize("sql, params", [
    ("SELECT * FROM t WHERE id = ?", ()),          # too few
    ("SELECT * FROM t", (1,)),                      # too many
])
def test_wrong_number_of_parameters(sql, params):
    with pytest.raises(minidb.ProgrammingError):
        _bind_parameters(sql, params)


@pytest.mark.parametrize("value", [None, True, 1.5, b"bytes"])
def test_unsupported_parameter_types(value):
    with pytest.raises(minidb.NotSupportedError):
        _bind_parameters("SELECT * FROM t WHERE id = ?", (value,))


def test_module_globals_required_by_pep_249():
    assert minidb.apilevel == "2.0"
    assert minidb.paramstyle == "qmark"
    assert issubclass(minidb.IntegrityError, minidb.DatabaseError)
    assert issubclass(minidb.DatabaseError, minidb.Error)


# ---------- Against a running server ----------

@pytest.fixture(scope="module")
def conn(server):
    connection = minidb.connect(**server)
    cur = connection.cursor()
    cur.execute("CREATE TABLE users (id INT, name VARCHAR(32), age INT)")
    cur.executemany("INSERT INTO users VALUES (?, ?, ?)",
                    [(i, f"user{i}", 20 + i % 30) for i in range(1, 101)])
    yield connection
    connection.close()


def test_executemany_reports_total_rowcount(conn):
    cur = conn.cursor()
    cur.executemany("INSERT INTO users VALUES (?, ?, ?)", [(1001, "a", 1), (1002, "b", 2)])
    assert cur.rowcount == 2


def test_select_description_and_fetch_methods(conn):
    cur = conn.cursor()
    cur.execute("SELECT * FROM users WHERE id BETWEEN ? AND ?", (5, 8))

    assert [d[0] for d in cur.description] == ["id", "name", "age"]
    assert cur.description[0][1] == minidb.NUMBER
    assert cur.description[1][1] == minidb.STRING
    assert cur.rowcount == 4

    assert cur.fetchone() == (5, "user5", 25)
    assert cur.fetchmany(2) == [(6, "user6", 26), (7, "user7", 27)]
    assert cur.fetchall() == [(8, "user8", 28)]
    assert cur.fetchone() is None


def test_cursor_is_iterable(conn):
    cur = conn.cursor()
    cur.execute("SELECT id FROM users WHERE id < ?", (4,))
    assert [row[0] for row in cur] == [1, 2, 3]


def test_strings_with_quotes_round_trip(conn):
    cur = conn.cursor()
    cur.execute("INSERT INTO users VALUES (?, ?, ?)", (2000, "it's a 'test' ?", 1))
    cur.execute("SELECT name FROM users WHERE id = ?", (2000,))
    assert cur.fetchone() == ("it's a 'test' ?",)


@pytest.mark.parametrize("sql, error", [
    ("INSERT INTO users VALUES (1, 'dup', 1)", minidb.IntegrityError),
    ("INSERT INTO users VALUES (3000, 'xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx', 1)", minidb.DataError),
    ("INSERT INTO users VALUES ('a', 'b', 1)", minidb.DataError),
    ("SELECT * FROM nope", minidb.ProgrammingError),
    ("SELEC * FROM users", minidb.ProgrammingError),
])
def test_server_errors_map_to_pep_249_exceptions(conn, sql, error):
    with pytest.raises(error):
        conn.cursor().execute(sql)


def test_fetch_after_insert_is_an_error(conn):
    cur = conn.cursor()
    cur.execute("INSERT INTO users VALUES (?, ?, ?)", (2001, "x", 1))
    with pytest.raises(minidb.ProgrammingError):
        cur.fetchall()


def test_server_reports_execution_time(conn):
    cur = conn.cursor()
    cur.execute("SELECT * FROM users WHERE id = 1")
    assert cur.execution_ms >= 0


def test_closed_connection_and_cursor(server):
    connection = minidb.connect(**server)
    cur = connection.cursor()
    cur.close()
    with pytest.raises(minidb.InterfaceError):
        cur.execute("SHOW TABLES")
    connection.close()
    with pytest.raises(minidb.InterfaceError):
        connection.cursor()


def test_unreachable_server_raises_operational_error():
    with pytest.raises(minidb.OperationalError):
        minidb.connect(host="127.0.0.1", port=1, timeout=2)
