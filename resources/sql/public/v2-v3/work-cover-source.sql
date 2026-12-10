CREATE TABLE IF NOT EXISTS work_cover_source (
    work_id INTEGER NOT NULL,
    url TEXT NOT NULL CHECK (trim(url) <> ''),
    position INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (work_id, url),
    FOREIGN KEY (work_id) REFERENCES work(work_id) ON DELETE CASCADE
);
