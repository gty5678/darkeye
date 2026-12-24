CREATE TABLE IF NOT EXISTS crawl_receipt (
    task_id TEXT PRIMARY KEY,
    work_id INTEGER NOT NULL,
    original_cover TEXT NOT NULL,
    cover_pending INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS db_version (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    version TEXT NOT NULL,
    applied_at DATETIME DEFAULT (datetime('now', 'localtime')),
    description TEXT
);
INSERT INTO db_version(version, description) VALUES ('4', '新增作品采集入库回执');
PRAGMA user_version = 4;
