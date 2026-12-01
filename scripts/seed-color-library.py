"""造一个「用了很久」的取色库，给颜色面板性能探针用：1000 条取色历史（默认容量上限）+ 300 个收藏。
表结构和 ColorLibrary.h 里 v1 的建表语句一致（user_version=1），扩展表由程序第一次打开时自己补。

    python scripts/seed-color-library.py <colors.sqlite 路径> [历史条数] [收藏个数]
"""
import os
import sqlite3
import sys

path = sys.argv[1]
history_count = int(sys.argv[2]) if len(sys.argv) > 2 else 1000
favorite_count = int(sys.argv[3]) if len(sys.argv) > 3 else 300
os.makedirs(os.path.dirname(path), exist_ok=True)
if os.path.exists(path):
    os.remove(path)
db = sqlite3.connect(path)
db.executescript(
    "CREATE TABLE prefs(id INTEGER PRIMARY KEY CHECK(id=1),capacity INTEGER NOT NULL DEFAULT 1000,copies INTEGER NOT NULL DEFAULT 0,"
    "coords INTEGER NOT NULL DEFAULT 0,page INTEGER NOT NULL DEFAULT 0);INSERT INTO prefs(id)VALUES(1);"
    "CREATE TABLE history(id INTEGER PRIMARY KEY AUTOINCREMENT,event TEXT UNIQUE NOT NULL,rgba INTEGER NOT NULL,utc TEXT NOT NULL,"
    "source TEXT NOT NULL,parent INTEGER NOT NULL DEFAULT 0,x INTEGER,y INTEGER);"
    "CREATE TABLE favorites(id INTEGER PRIMARY KEY AUTOINCREMENT,rgba INTEGER NOT NULL,utc TEXT NOT NULL,updated TEXT NOT NULL,"
    "name TEXT NOT NULL,tags TEXT NOT NULL,rank INTEGER NOT NULL);PRAGMA user_version=1;")
utc = '2026-12-01T05:00:00.000Z'   # 24 个字符
assert len(utc) == 24
db.executemany("INSERT INTO history(event,rgba,utc,source,parent,x,y) VALUES(?,?,?,?,0,?,?)",
               [(f'seed-{i:06d}', (0xFF000000 | (i * 2654435761 & 0xFFFFFF)), utc, 'screen' if i % 2 else 'editor', i % 1920, i % 1080)
                for i in range(history_count)])
db.executemany("INSERT INTO favorites(rgba,utc,updated,name,tags,rank) VALUES(?,?,?,?,?,?)",
               [((0xFF000000 | (i * 40503 & 0xFFFFFF)), utc, utc, f'收藏 {i}', '测试 种子', i) for i in range(favorite_count)])
db.commit()
db.close()
print(f'seeded {path}: {history_count} history, {favorite_count} favorites')
