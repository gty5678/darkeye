-- Guard json_each against invalid JSON and non-array roots in older libraries.
WITH entries AS (
    SELECT w.work_id, item.key AS position,
           CASE WHEN item.type = 'object' THEN item.value ELSE '{}' END AS entry
    FROM %1.work w
    JOIN json_each(CASE WHEN json_valid(w.fanart) THEN
                           CASE WHEN json_type(w.fanart) = 'array' THEN w.fanart ELSE '[]' END
                       ELSE '[]' END) item
), images AS (
    SELECT work_id, position,
           CASE WHEN json_type(entry, '$.url') = 'text'
                THEN NULLIF(trim(json_extract(entry, '$.url'), char(9, 10, 11, 12, 13, 32)), '') END AS url,
           CASE WHEN json_type(entry, '$.file') = 'text'
                THEN NULLIF(trim(json_extract(entry, '$.file'), char(9, 10, 11, 12, 13, 32)), '') END AS local_file
    FROM entries
)
INSERT INTO main.work_fanart(work_id, position, url, local_file)
SELECT work_id, position, url, local_file
FROM images
WHERE url IS NOT NULL OR local_file IS NOT NULL
ORDER BY work_id, position;
