"""SQLAlchemy dialect for MiniDB, so SQLAlchemy and pandas can use it:

    from sqlalchemy import create_engine
    import pandas as pd

    engine = create_engine("minidb://localhost:5433")
    df = pd.read_sql("SELECT * FROM users WHERE id > 10", engine)

A dialect tells SQLAlchemy which DB-API driver to use, how to connect,
what SQL features the database supports, and how to look up tables and
columns (reflection). It is registered under the name "minidb" in
pyproject.toml, which is what makes "minidb://" URLs work.
"""

from sqlalchemy import types as sqltypes
from sqlalchemy.engine import default


class MiniDBDialect(default.DefaultDialect):
    name = "minidb"
    driver = "minidb"

    # Use the same parameter style as the driver:  WHERE id = ?
    default_paramstyle = "qmark"
    supports_statement_cache = True

    # SQL features MiniDB does not have
    supports_alter = False
    supports_sequences = False
    supports_native_boolean = False
    supports_native_decimal = False
    supports_default_values = False
    supports_empty_insert = False
    supports_multivalues_insert = True   # INSERT ... VALUES (...), (...)
    postfetch_lastrowid = False

    @classmethod
    def import_dbapi(cls):
        import minidb
        return minidb

    def create_connect_args(self, url):
        # minidb://host:port  ->  minidb.connect(host=..., port=...)
        return [], {"host": url.host or "localhost", "port": url.port or 5433}

    # MiniDB has no transactions or isolation levels (every statement is saved
    # immediately), so there is nothing to roll back or configure.
    def do_rollback(self, dbapi_connection):
        pass

    def get_isolation_level(self, dbapi_connection):
        return "AUTOCOMMIT"

    def _get_default_schema_name(self, connection):
        return None

    def do_ping(self, dbapi_connection):
        dbapi_connection._request("GET", "/health")
        return True

    # ---------- Reflection: built on SHOW TABLES and DESCRIBE ----------

    def get_table_names(self, connection, schema=None, **kw):
        return [row[0] for row in connection.exec_driver_sql("SHOW TABLES")]

    def has_table(self, connection, table_name, schema=None, **kw):
        return table_name.lower() in self.get_table_names(connection)

    def get_columns(self, connection, table_name, schema=None, **kw):
        columns = []
        for name, type_text, is_key in connection.exec_driver_sql(f"DESCRIBE {table_name}"):
            if type_text == "INT":
                column_type = sqltypes.Integer()
            else:  # VARCHAR(n)
                column_type = sqltypes.String(int(type_text[len("VARCHAR("):-1]))
            columns.append({
                "name": name,
                "type": column_type,
                "nullable": is_key != "YES",
                "default": None,
                "autoincrement": False,
            })
        return columns

    def get_pk_constraint(self, connection, table_name, schema=None, **kw):
        keys = [name for name, _, is_key in connection.exec_driver_sql(f"DESCRIBE {table_name}")
                if is_key == "YES"]
        return {"constrained_columns": keys, "name": None}

    def get_foreign_keys(self, connection, table_name, schema=None, **kw):
        return []

    def get_indexes(self, connection, table_name, schema=None, **kw):
        return []

    def get_view_names(self, connection, schema=None, **kw):
        return []


dialect = MiniDBDialect
