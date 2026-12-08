ALTER TABLE actor_name ADD COLUMN zh_tw TEXT;
ALTER TABLE actor_name ADD COLUMN ko TEXT;
ALTER TABLE actress_name ADD COLUMN zh_tw TEXT;
ALTER TABLE actress_name ADD COLUMN ko TEXT;

ALTER TABLE tag_type ADD COLUMN name_ja TEXT;
ALTER TABLE tag_type ADD COLUMN name_zh_tw TEXT;
ALTER TABLE tag_type ADD COLUMN name_ko TEXT;
ALTER TABLE tag DROP COLUMN group_id;

CREATE TABLE IF NOT EXISTS db_version (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    version TEXT NOT NULL,
    applied_at DATETIME DEFAULT (datetime('now', 'localtime')),
    description TEXT
);
INSERT INTO db_version(version, description) VALUES('3', '支持姓名、作品标题和剧情的繁体中文和韩语，以及标签名称语言、标签类型多语言、自定义封面地址、作品封面来源、FANZA 视频与 DVD 商品 ID、DUGA 和 MGS 商品 ID 以及片商和厂牌单一名称、演员头像锁定，移除标签互斥组');
PRAGMA user_version = 3;
