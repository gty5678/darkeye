DROP VIEW IF EXISTS v_work_all_info;
UPDATE maker
SET jp_name = cn_name
WHERE NULLIF(TRIM(jp_name, char(9, 10, 11, 12, 13, 32, 12288)), '') IS NULL;
ALTER TABLE maker DROP COLUMN cn_name;
