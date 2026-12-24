CREATE TABLE IF NOT EXISTS crawl_queue (
    task_id TEXT PRIMARY KEY,
    serial TEXT NOT NULL,
    position INTEGER NOT NULL,
    descriptor TEXT NOT NULL,
    status TEXT NOT NULL CHECK(status IN ('queued','running','retry','review','succeeded','failed','cancelled')),
    claimed INTEGER NOT NULL DEFAULT 0,
    updated INTEGER NOT NULL DEFAULT(unixepoch())
);
CREATE UNIQUE INDEX IF NOT EXISTS crawl_pending_serial ON crawl_queue(serial)
    WHERE status IN ('queued','running','retry','review');
CREATE INDEX IF NOT EXISTS crawl_order ON crawl_queue(position);
CREATE INDEX IF NOT EXISTS crawl_history ON crawl_queue(updated DESC)
    WHERE status IN ('succeeded','failed','cancelled');
CREATE TRIGGER IF NOT EXISTS crawl_trim AFTER UPDATE OF status ON crawl_queue
WHEN NEW.status IN ('succeeded','failed','cancelled')
BEGIN
    DELETE FROM crawl_queue WHERE rowid IN (
        SELECT rowid FROM crawl_queue WHERE status IN ('succeeded','failed','cancelled')
        ORDER BY updated DESC,rowid DESC LIMIT -1 OFFSET 500
    );
END;
PRAGMA user_version = 3;
