ALTER TABLE actor_name ADD COLUMN zh_tw TEXT;
ALTER TABLE actor_name ADD COLUMN ko TEXT;
ALTER TABLE actress_name ADD COLUMN zh_tw TEXT;
ALTER TABLE actress_name ADD COLUMN ko TEXT;

CREATE TABLE IF NOT EXISTS db_version (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    version TEXT NOT NULL,
    applied_at DATETIME DEFAULT (datetime('now', 'localtime')),
    description TEXT
);
INSERT INTO db_version(version, description) VALUES('3', '支持男女优姓名与作品标题、剧情的繁体中文和韩语');
PRAGMA user_version = 3;
