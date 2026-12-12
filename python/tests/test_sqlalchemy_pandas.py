"""Tests for the SQLAlchemy dialect and pandas integration."""

import pandas as pd
import pytest
import sqlalchemy as sa


@pytest.fixture(scope="module")
def engine(server):
    engine = sa.create_engine(f"minidb://{server['host']}:{server['port']}")
    with engine.connect() as conn:
        conn.exec_driver_sql("CREATE TABLE employees (id INT, name VARCHAR(20), salary INT)")
        conn.exec_driver_sql("INSERT INTO employees VALUES " +
                             ", ".join(f"({i}, 'emp{i}', {1000 * i})" for i in range(1, 501)))
    yield engine
    engine.dispose()


def test_text_query_with_named_parameters(engine):
    with engine.connect() as conn:
        rows = conn.execute(sa.text("SELECT id, name FROM employees WHERE id < :n"), {"n": 4}).all()
    assert rows == [(1, "emp1"), (2, "emp2"), (3, "emp3")]


def test_reflection(engine):
    inspector = sa.inspect(engine)
    assert inspector.get_table_names() == ["employees"]
    assert inspector.has_table("employees")
    assert not inspector.has_table("missing")

    columns = inspector.get_columns("employees")
    assert [c["name"] for c in columns] == ["id", "name", "salary"]
    assert isinstance(columns[0]["type"], sa.Integer)
    assert isinstance(columns[1]["type"], sa.String) and columns[1]["type"].length == 20
    assert inspector.get_pk_constraint("employees")["constrained_columns"] == ["id"]


def test_core_select_on_reflected_table(engine):
    employees = sa.Table("employees", sa.MetaData(), autoload_with=engine)
    stmt = sa.select(employees.c.id, employees.c.salary).where(employees.c.id >= 499)
    with engine.connect() as conn:
        assert conn.execute(stmt).all() == [(499, 499000), (500, 500000)]


def test_pandas_read_sql(engine):
    df = pd.read_sql("SELECT * FROM employees WHERE id BETWEEN 1 AND 100", engine)
    assert df.shape == (100, 3)
    assert list(df.columns) == ["id", "name", "salary"]
    assert df["id"].dtype == "int64"
    assert df["salary"].mean() == 50500


def test_pandas_read_sql_with_params(engine):
    df = pd.read_sql(sa.text("SELECT * FROM employees WHERE name = :name"), engine, params={"name": "emp7"})
    assert df.to_dict("records") == [{"id": 7, "name": "emp7", "salary": 7000}]


def test_pandas_read_sql_table(engine):
    df = pd.read_sql_table("employees", engine)
    assert len(df) == 500


def test_explain_through_pandas(engine):
    plan = pd.read_sql("EXPLAIN SELECT * FROM employees WHERE id = 5", engine)["plan"]
    assert plan[0].startswith("IndexScan")
