CREATE TABLE IF NOT EXISTS work_fanart (
    fanart_id INTEGER PRIMARY KEY AUTOINCREMENT,
    work_id INTEGER NOT NULL REFERENCES work(work_id) ON DELETE CASCADE,
    position INTEGER NOT NULL CHECK (position >= 0),
    url TEXT,
    local_file TEXT,
    CHECK (COALESCE(length(trim(url)), 0) > 0 OR COALESCE(length(trim(local_file)), 0) > 0)
);

CREATE INDEX IF NOT EXISTS idx_work_fanart_position ON work_fanart(work_id, position);
CREATE INDEX IF NOT EXISTS idx_work_fanart_local_file ON work_fanart(local_file COLLATE NOCASE)
    WHERE local_file IS NOT NULL;
