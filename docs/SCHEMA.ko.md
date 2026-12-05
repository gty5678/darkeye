# DarkEye 데이터베이스 Schema { #darkeye-schema }

Sqlite를 사용해서, 주로 제로 구성입니다.

설계된 ERD 이미지는 Excalidraw를 통해 볼 수 있습니다. 데이터베이스 전체의 구조는 이렇습니다.


SQLite를 사용하여 저장하고 UTF8을 사용하여 텍스트를 처리합니다.
Excel에서 출력할 때 utf8를 입력합니다
SQLite에서 utf8를 설정합니다
일본어 문제와 관련해서



상태 분류
- [영어: Activity]
- 한쪽에서 한 쪽으로 (정신적으로 정상이지만 섹스를 할 수 있습니다)
- "정신적인 저항"
- 정신적으로 용납하지만, 신체적으로 섹스를 하고, 반성감을 가지고, 수치심이나 저항 없이 쾌락과 용납을 나타내며, 전제 조건이 비효율적이다.)
- 수치심, 심리적 저항 + 만족감은 도덕적 부담이나 사회적 불안을 섞고 있으며 신체를 감추는 행동, 발톱, 피집이, 강제, 얼굴 적색, 전제 조건이 비활성)
- 고 강도, 학대하지만 성욕을 원하고, 전제 조건이 비활성)
- 무관심 (애를 표현하지 않고 상태가 없고, 전제 조건이 비활성)



> `resources/sql/initTABLE.sql` (공립 도서관) 와 `resources/sql/initPrivateTable.sql` (개인 도서관) 를 기반으로 정리합니다.

---

## 1 개요 { #_1 }

| 데이터베이스 | 문서 | 사용법 |
|--------|------|------|
|  **public.db**  | initTABLE.sql | 작품, 여자, 남자, 레이블, 제작자 등 공공 메타데이터 |
|  **private.db**  | initPrivateTable.sql | 개인 행동 데이터 수집, 유방관리, 성관계, 아침식사 등 |

** 주의 **: `tag` 테이블은 `tag_type`에 의존하고, `prefix_maker_relation`은 `maker`에 의존한다. `tag_type`와 `maker`는 씨 데이터 또는 마이그레이션 스크립트에서 생성될 수 있다.

---

## 2 공용서 (public.db) { #publicdb }

### 2.1  ⁇  작품 목록 { #21-work }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| work_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| serial_number | TEXT | NOT NULL, UNIQUE | 번호 |
| director | TEXT |  | 감독 |
| story | TEXT |  | 사용자 정의 시나리오 |
| release_date | TEXT |  | 출간 시간 |
| image_url | TEXT |  | 표지판 사진 경로 |
| video_url | TEXT |  | 비디오 경로 |
| cn_title | TEXT |  | 중국어 제목 |
| jp_title | TEXT |  | 일본어 제목 |
| cn_story | TEXT |  | 중국어 극장 |
| jp_story | TEXT |  | 일본어 극장 |
| create_time | TEXT | DEFAULT now | 창조시간 |
| update_time | TEXT | DEFAULT now | 업데이트 시간 |
| is_deleted | INTEGER | DEFAULT 0 | 부드러운 지표를 삭제 |
| javtxt_id | INTEGER |  | JavTxt 연결 ID |

**Trigger**: `update_work_timestamp` ⁇  업데이트 시 자동으로 업데이트 `update_time`

---

### 2.2 여배우  ⁇ { #22-actress }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| actress_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| birthday | TEXT |  | 생일 |
| height | INTEGER |  | 키 (cm) |
| bust | INTEGER |  | 가슴을 둘러싼 |
| waist | INTEGER |  | 벨트 |
| hip | INTEGER |  | 포위 |
| cup | TEXT | | 뚜 ⁇ |
| debut_date | TEXT |  | 출국 날짜 |
| need_update | INTEGER | DEFAULT 1 | 1 = 설치류 업데이트가 필요하고 0 = 필요없습니다 |
| create_time | TEXT | DEFAULT now | 창조시간 |
| update_time | TEXT | DEFAULT now | 업데이트 시간 |
| image_urlA | TEXT |  | A의 머리 |
| image_urlB | TEXT |  | B의 모습 |
| minnano_url | TEXT |  | 미나노 링크 |

**Trigger**: `update_actress_timestamp` ⁇  업데이트 시 자동으로 업데이트 `update_time`

---

### 2.3 actress_name  ⁇  여배우 이름 목록 { #23-actress_name }

다양한 이름과 이름 변경 체인을 지원합니다.

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| actress_name_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| actress_id | INTEGER | FK → actress | 여자 아이디 |
| name_type | INTEGER |  | 1 = 주명, 0 = 비 주명 |
| cn | TEXT |  | 중국어 이름 |
| jp | TEXT |  | 일본어 이름 |
| en | TEXT |  | 영어 이름 |
| kana | TEXT |  | 가짜 이름 |
| redirect_actress_name_id | INTEGER | FK → actress_name | 이름 변경 체인, NULL는 최신 이름을 나타냅니다 |

---

### 2.4 work_actress_relation  ⁇  작품 - 여배우 관계 목록 { #24-work_actress_relation- }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| work_actress_relation_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| work_id | INTEGER | FK → work, NOT NULL | 작품 ID |
| actress_id | INTEGER | FK → actress, NOT NULL | 여자 아이디 |
| job | TEXT |  | [일본어] |
| age | TEXT |  | 연령: (청년) |
| married | TEXT |  | 그리고 저는 이 모든 것을 알고 있습니다. |
| state | TEXT |  | 상태 (동동) |

---

### 2.5 Manufacturer  ⁇  제조업체 목록 { #25-manufacturer }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| manufacturer_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| cn_name | TEXT |  | 중국어 이름 |
| jp_name | TEXT |  | 일본어 이름 |
| aliases | TEXT |  | 다른 이름 |
| detail | TEXT |  | 다른 정보 |
| logo_url | TEXT |  | 로고 경로 |

> 참고: 마이그레이션 스크린은 `maker` 테이블로 마이그레이션되며, `prefix_maker_relation`는 `maker`를 참조합니다.

---

### 2.6 label  ⁇  공장 표 { #26-label }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| label_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| jp_name | TEXT |  | 일본어 이름 |
| detail | TEXT |  | 다른 정보 |

---

### 2.7 태그  ⁇  표 { #27-tag }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| tag_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| tag_name | TEXT | NOT NULL, UNIQUE | 로그네임 |
| tag_type_id | INTEGER | FK → tag_type | 태그 타입 ID |
| color | TEXT | DEFAULT '#cccccc' | 색상 (x) |
| redirect_tag_id | INTEGER | FK → tag | 타겟 Tag_id |
| detail | TEXT |  | 설명 |

---

### 2.8 work_tag_relation  ⁇ { #28-work_tag_relation- }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| work_tag_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| work_id | INTEGER | FK → work | 작품 ID |
| tag_id | INTEGER | FK → tag | 로그 ID |

**UNIQUE**(work_id, tag_id)  ⁇  반복 연결을 방지하기 위해

---

### 2.9 배우  ⁇  남녀 성적 { #29-actor }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| actor_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| birthday | TEXT |  | 생년 |
| height | INTEGER |  | 키 |
| handsome | INTEGER |  | 값은 0/1/2 |
| fat | INTEGER |  | 뚱뚱하고 가늘고 0/1/2 |
| need_update | INTEGER | DEFAULT 1 | 업데이트가 필요한지 |
| create_time | TEXT | DEFAULT now | 창조시간 |

---

### 2.10 actor_name  ⁇  남녀의 명칭 목록 { #210-actor_name }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| actor_name_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| actor_id | INTEGER | FK → actor | 유니콘 ID |
| name_type | INTEGER |  | 1 = 주명, 0 = 비 주명 |
| cn | TEXT |  | 중국어 이름 |
| jp | TEXT |  | 일본어 이름 |
| en | TEXT |  | 영어 이름 |
| kana | TEXT |  | 가짜 이름 |

---

### 2.11 work_actor_relation  ⁇ { #211-work_actor_relation- }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| work_actor_relation_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| work_id | INTEGER | FK → work, NOT NULL | 작품 ID |
| actor_id | INTEGER | FK → actor, NOT NULL | 유니콘 ID |

---

### 2.12 prefix_maker_relation  ⁇  번호 전두환-영화상사관계표 { #212-prefix_maker_relation- }

이 비디오는 제작자에게 번호를 입력하여 표시합니다.

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| prefix_maker_relation_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| prefix | TEXT |  | 수호 전두엽 (SSIS) |
| maker_id | INTEGER | FK → maker | 사업자 ID |

---

## 3 - 사립 도서관 (private.db) { #privatedb }

### 3.1 db_version  ⁇  데이터베이스 버전 목록 { #31-db_version }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| version | TEXT | NOT NULL | 에디션 번호 |
| applied_at | DATETIME | DEFAULT now | 사용시간 |
| description | TEXT |  | 설명 |

---

### 3.2 favourite_actress  ⁇  여배우 목록 { #32-favorite_actress }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| favorite_actress_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| actress_id | INTEGER | UNIQUE, NOT NULL | 공용 라이브러리 actress_id |
| jp_name | TEXT | NOT NULL | 일본어 이름 백업 |
| added_time | TEXT | NOT NULL, DEFAULT now | 수집 시간 |

---

### 3.3 favorite_work  ⁇ { #33-favorite_work }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| favorite_work_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| work_id | INTEGER | UNIQUE, NOT NULL | 공용 라이브러리 work_id |
| serial_number | TEXT | UNIQUE, NOT NULL | 번호 백업 |
| added_time | TEXT | NOT NULL, DEFAULT now | 수집 시간 |

---

### 3.4 love_making  ⁇  사랑 기록표 { #34-love_making }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| love_making_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| event_time | TEXT |  | 시간 (정확한 시간) |
| rating | INTEGER | NOT NULL, CHECK(1-5) | 만족도 1 5 |
| comment | TEXT |  | 평가 |
| create_time | TEXT | DEFAULT now | 창조시간 |
| update_time | TEXT | DEFAULT now | 업데이트 시간 |

**Trigger**: `update_love_making_timestamp` ⁇  업데이트 시 자동으로 업데이트 `update_time`

---

### 3.5 masturbation  ⁇   ⁇  관 기록표 { #35-masturbation }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| masturbation_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| work_id | INTEGER |  | 관련 저작물 ID |
| serial_number | TEXT |  | 숫자가 부적절합니다 |
| start_time | TEXT |  | 비행시간 (정확한 시간: 분) |
| tool_name | TEXT |  | 도구 (손 / 비행기 컵 등) |
| rating | INTEGER | NOT NULL, CHECK(1-5) | 만족도 1 5 |
| comment | TEXT |  | 댓글 |
| create_time | TEXT | DEFAULT now | 창조시간 |
| update_time | TEXT | DEFAULT now | 업데이트 시간 |

---

### 3.6 성적_ arousal 오전 발음 기록표 { #36-sexual_arousal }

| 명칭 | 유형 | 제약 | 설명 |
|------|------|------|------|
| sexual_arousal_id | INTEGER | PK, AUTOINCREMENT | 주요 키 |
| arousal_time | TEXT |  | 새벽 시간 (정확한 시간) |
| comment | TEXT |  | [평론] 꿈이 담긴 것 |
| create_time | TEXT | DEFAULT now | 창조시간 |
| update_time | TEXT | DEFAULT now | 업데이트 시간 |

**Trigger**: `update_sexual_arousal_timestamp` ⁇  업데이트 시 자동으로 업데이트 `update_time`

---

## 네, 의존표 (이번 init 스크립트에서 정의되지 않은) { #init }

다음 표는 `initTABLE.sql`/`initPrivateTable.sql`에서 정의되지 않지만 염기 데이터 또는 마이그레이션 스크립트에서 가져온 것일 수 있습니다.

### 태그_ 타입  ⁇  표기 유형 목록 { #tag_type }

| 명칭 | 유형 | 설명 |
|------|------|------|
| tag_type_id | INTEGER | 주요 키 |
| tag_type_name | TEXT | 간단한 중국어 주명 |
| name_ja | TEXT | 일본어 이름 |
| name_zh_tw | TEXT | 복합중국어 이름 |
| name_ko | TEXT | 한국어 이름 |
| tag_order | INTEGER | 순서 |

### maker  ⁇  제작자 목록 { #maker-manufacturer }

| 명칭 | 유형 | 설명 |
|------|------|------|
| maker_id | INTEGER | 주요 키 |
| jp_name | TEXT | 일본어 이름 |
| aliases | TEXT | 다른 이름 |
| detail | TEXT | 설명 |
| logo_url | TEXT | 로고 경로 |

---

## 다섯째, { #_2 }

```
┌─────────┐       ┌──────────────────────┐       ┌─────────┐
│  work   │───────│ work_actress_relation│───────│ actress │
└────┬────┘       └──────────────────────┘       └────┬────┘
     │                                                 │
     │            ┌──────────────────────┐            │
     └────────────│ work_tag_relation    │            │
     │            └──────────┬───────────┘            │
     │                       │                        │
     │            ┌──────────▼───────────┐            │
     │            │        tag           │            │
     │            └──────────┬───────────┘            │
     │                       │                        │
     │            ┌──────────▼───────────┐     ┌──────▼──────┐
     │            │     tag_type         │     │ actress_name│
     │            └──────────────────────┘     └─────────────┘
     │
     │            ┌──────────────────────┐       ┌─────────┐
     └────────────│ work_actor_relation  │───────│  actor  │
                  └──────────────────────┘       └────┬────┘
                                                      │
                                               ┌──────▼──────┐
     ┌──────────────────────┐                  │ actor_name │
     │ prefix_maker_relation│──────────────────└─────────────┘
     └──────────┬───────────┘
                │
     ┌──────────▼───────────┐
     │       maker          │
     └──────────────────────┘

【私有库 - 引用公共库 ID】
┌─────────────────┐     actress_id     ┌─────────┐
│ favorite_actress│───────────────────→│ actress │
└─────────────────┘                    └─────────┘

┌─────────────────┐     work_id        ┌─────┐
│ favorite_work   │───────────────────→│work │
└─────────────────┘                    └─────┘

┌──────────────┐    work_id (软引用)
│ masturbation │ ────────────────────→ work
└──────────────┘
```

---

## 6. 도서관 간 문의 설명 { #_3 }

사립 도서관은 `ATTACH DATABASE`를 통해 `priv`로 부착되어 있으며, 공공 도서관은 주 도서관이다.

```sql
-- 跨库：撸管记录关联作品
SELECT m.*, w.serial_number
FROM priv.masturbation m
LEFT JOIN work w ON m.work_id = w.work_id;
```
