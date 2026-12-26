import pathlib
import sqlite3
import sys


def make(directory, minor, filler):
    directory.mkdir(parents=True, exist_ok=True)
    file = directory / "proj.db"
    file.unlink(missing_ok=True)
    database = sqlite3.connect(file)
    # Small pages and many rows force interior b-tree pages.
    database.execute("PRAGMA page_size = 512")
    for i in range(filler):
        database.execute(f"CREATE TABLE filler_{i}(id INTEGER PRIMARY KEY, name TEXT)")
    database.execute(
        "CREATE TABLE metadata(key TEXT NOT NULL PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID"
    )
    rows = [
        ("DATABASE.LAYOUT.VERSION.MAJOR", "1"),
        ("DATABASE.LAYOUT.VERSION.MINOR", str(minor)),
        ("PROJ.VERSION", "9.4.0"),
    ]
    rows += [(f"FILLER.{i:04}", "x" * 20) for i in range(filler)]
    database.executemany("INSERT INTO metadata VALUES (?, ?)", rows)
    database.commit()
    database.close()


root = pathlib.Path(sys.argv[1])
make(root / "small", 3, 0)
make(root / "large", 4, 200)
make(root / "old", 0, 0)
