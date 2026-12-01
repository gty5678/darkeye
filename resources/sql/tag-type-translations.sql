WITH defaults(id, name, ja, zh_tw, ko) AS (VALUES
    (1, '基本信息', '基本情報', '基本資訊', '기본 정보'),
    (3, '题材', '題材', '題材', '소재'),
    (4, '衣着', '服装', '衣著', '의상'),
    (5, '做爱相关', '性行為関連', '性行為相關', '성행위 관련'),
    (6, '地点环境', '場所・環境', '地點與環境', '장소 및 환경'),
    (7, '经典剧情', '定番のストーリー', '經典劇情', '전형적인 줄거리'),
    (8, '噱头', '企画・演出', '噱頭', '기획 요소'),
    (9, '身材与发型', '体型・髪型', '身材與髮型', '체형 및 헤어스타일'),
    (10, '特殊镜头', '特殊ショット', '特殊鏡頭', '특수 장면'),
    (11, '默认分类', '既定の分類', '預設分類', '기본 분류'),
    (15, 'Fanza信息', 'FANZA情報', 'FANZA 資訊', 'FANZA 정보')
)
UPDATE tag_type
SET name_ja = COALESCE(tag_type.name_ja, defaults.ja),
    name_zh_tw = COALESCE(tag_type.name_zh_tw, defaults.zh_tw),
    name_ko = COALESCE(tag_type.name_ko, defaults.ko)
FROM defaults
WHERE tag_type.tag_type_id = defaults.id AND tag_type.tag_type_name = defaults.name;
