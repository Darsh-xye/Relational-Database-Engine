# minidb (Python)

DB-API 2.0 (PEP 249) driver and SQLAlchemy dialect for the MiniDB server.

```bash
pip install -e "python[pandas]"     # from the repository root
```

```python
import minidb
conn = minidb.connect(host="localhost", port=5433)
cur = conn.cursor()
cur.execute("SELECT * FROM users WHERE id BETWEEN ? AND ?", (1, 10))
print(cur.fetchall())

import pandas as pd
from sqlalchemy import create_engine
engine = create_engine("minidb://localhost:5433")
df = pd.read_sql("SELECT * FROM users WHERE id > 10", engine)
```

See the main README for details and limitations.
