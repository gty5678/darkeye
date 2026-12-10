# 보안 정책) { #security-policy }

이 프로젝트 ** DarkEye **은 개인 정보 보호 및 현지 통제를 강조하는 로컬로 운영되는 비디오 메타 데이터 관리 및 분석 소프트웨어입니다. 이 문서에서는 해당 프로젝트의 데이터 저장 장소, 안전 고려 사항 및 보안 문제를 어떻게 보고할 수 있는지 설명합니다.

## 데이터 저장 및 목록 구조 { #_1 }
### 1.1.2 이전 { #112 }
- 공공 데이터는 `resources/public` 디렉터에 저장되어 있으며, 여기에는 다음과 같은 것들이 포함됩니다.
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- 개인 데이터 (예를 들어, 더 민감한 사용자 정의 정보) 는 `resources/private` 디렉터스에 저장됩니다.
- 일기 `log`
- 프로파일 `settings.ini`
실제적으로 필요한 적절한 백업 및 보호에 따라 해당 카테고리를 공공 공유 디스크에 직접 노출하거나 무단으로 동기화된 서비스로 제공하지 않는 것이 좋습니다.

### 1.1.2-1.2.4 { #112-124 }
- 공공 데이터는 `data/public` 디렉터에 저장되어 있으며, 여기에는 다음과 같은 것들이 포함됩니다.
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- 개인 데이터 (예를 들어, 더 민감한 사용자 정의 정보) 는 `data/private` 디렉터스에 저장됩니다.
`data` 파일이 아래쪽에 있습니다.
- `settings.ini` 설정
- `shortcuts.json` 사용자 지정 단축키
- `crawler_nav_buttons.json` json에 의해 운영되는 외链, 사용자가 웹 사이트를 직접 편집할 수 있습니다

실제적으로 필요한 적절한 백업 및 보호에 따라 해당 카테고리를 공공 공유 디스크에 직접 노출하거나 무단으로 동기화된 서비스로 제공하지 않는 것이 좋습니다.


### 1.2.5 및 이후 { #125 }
데이터들은 여전히 공공서재와 개인서비스로 나뉘어 있으며, 주요 변화는**프로그램 설치 목록과 실행 데이터 목록의 분리**이 글은 아래와 같습니다. `<数据目录>` 현재 실제 사용되고 있는 데이터 루트 카테고리를 나타냅니다. `data` 이 문서는

#### 데이터들이 어디에 있는지 구체적으로 { #_2 }

열리세요 **설정 → 일반**이 페이지에서 **데이터 디어 (data-dir)**이 작업의 실제 사용 장소는 확인될 수 있습니다.

** 표준 모형 (전용 표시도 없고 명시적으로 지정된 데이터 목록도 없다) **은 Qt의 `AppLocalDataLocation`에 의해 정해져 있는 시스템 현재 사용자들의 데이터 목록을 사용한다. 현재 조직 이름과 응용 프로그램 이름은 모두 `Darkeye`이며, 일반적으로 다음과 같다:

| 시스템 | 기본 데이터 목록 |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Darkeye\Darkeye` |
| macOS | `~/Library/Application Support/Darkeye/Darkeye` |

이 카테고리는 현재 시스템 사용자에 속하며 모바일 프로그램 파일은 데이터의 위치를 변경하지 않습니다.

** 휴대용 모델 **는 `portable.ini`에 의해 지정된 데이터 카테고리로, 공식 휴대용 가방의 배열은 다음과 같습니다.

| 시스템 | 휴대용 표시 위치 | 표기된 구성 | 실제 데이터 위치 |
| --- | --- | --- | --- |
| Windows | `DarkEye/app-<版本>/portable.ini` | `DataDirectory=../data` | `DarkEye/data/` |
| macOS |  `DarkEye/portable.ini`그리고 `Darkeye.app` 동급 |  `DataDirectory=data`  |  `DarkEye/data/`  |

설정은 `[Portable]` 계열에서 작성됩니다. 상대적인 경로가 ** `portable.ini`의 카테고리 **에서 기준이 되는 것이 아니라, 시작 시 작업 카테고리가 기준이 되는 것이지요. macOS의 데이터는 `.app` 외부에 위치하고 있으며 휴대용 패키지는 쓸 수 있는 카테고리에서 실행되어야 합니다.

고위 사용법은 `--data-dir`를 통해 다른 데이터 카테고리를 지정할 수 있다. 완전한 우선순위는: ** `--data-dir` → `DARKEYE_DATA_DIR` 환경 변수 → `portable.ini` → 시스템 사용자 데이터 카테고리 **이다. 명령줄 상대 경로를 시작 시 작업 카테고리를 기준으로, 환경 변수를 상대 경로를 프로그램 실행 가능한 파일의 카테고리를 기준으로 설정한다. 카테고리를 전환하는 것은 다른 데이터를 사용하여 원내 카테고리의 내용을 자동으로 이동하지 않을 것을 의미하며, 휴대전화 설정을 손상시키거나 데이터 카테고리가 작성되지 않을 때 오류를 보고하고 다른 데이터베이스로 조용히 전환하지 않습니다.

#### 어떻게 자료가 저장되는지 { #_3 }

기본 디렉터리 구조는 다음과 같습니다. 일부 파일은 해당 기능을 사용하여 생성되며 데이터베이스, 이미지 및 백업 위치도 경로 구성으로 개별적으로 수정할 수 있습니다:

```text
<数据目录>/
├── public/
│   ├── public.db                  # 공용 SQLite 데이터베이스
│   ├── workcovers/                # 작품 표지
│   ├── fanart/                    # 작품 스틸컷
│   ├── actressimages/             # 여배우 이미지
│   ├── actorimages/               # 남배우 이미지
│   └── public_backup/             # 공용 데이터베이스 백업
├── private/
│   ├── private.db                 # 개인 SQLite 데이터베이스
│   └── private_backup/            # 개인 데이터베이스 백업
├── settings.ini                   # 사용자 설정 및 경로 설정
├── shortcuts.json                 # 사용자 지정 단축키
├── crawler_nav_buttons.json       # 작품 외부 링크 설정
├── actress_nav_buttons.json       # 여배우 외부 링크 설정
├── actor_nav_buttons.json         # 남배우 외부 링크 설정
├── add_work_workspace_layout.json # 작품 추가 작업 공간 레이아웃
├── tag_management_workspace_layout.json # 태그 관리 작업 공간 레이아웃
├── logs/darkeye.log               # 실행 로그
├── cache/                        # 이미지·관계 그래프·번역 캐시
└── temp/                         # 임시 파일
```

- **구조화된 데이터**는 로컬 SQLite 파일에 저장됩니다. `public.db`에는 작품과 인물의 메타데이터가, `private.db`에는 컬렉션과 개인 활동 기록 등이 들어 있습니다. 공개 데이터베이스는 데이터 분류를 뜻하며 외부에 게시되거나 업로드되지 않습니다.
- **표지, 스틸컷, 인물 이미지**는 이미지 디렉터리에 개별 파일로 저장됩니다. 데이터베이스에는 관련 레코드가 들어 있습니다. `.db` 파일만 복사하면 이미지는 포함되지 않습니다.
- **설정과 화면 구성**은 각각 INI와 JSON 파일로 저장됩니다. 번역 API 키를 설정하면 `settings.ini`의 `Translation` 섹션 안에 있는 `ApiKey`에 저장됩니다.
- **개인 데이터베이스는 암호화되지 않습니다.** 일반 SQLite를 사용하며 INI, JSON, 이미지, 로그도 일반 로컬 파일입니다. WebDAV 암호는 운영 체제의 자격 증명 저장소에 보관됩니다. 포터블 데이터를 다른 기기로 옮긴 뒤에는 암호를 다시 입력해야 할 수 있습니다.

#### 공용 데이터베이스 `public/public.db`（스키마 버전 3） { #public-database }

| 테이블 | 저장 내용 | 필드 |
| --- | --- | --- |
| `work` | 작품 메타데이터. `serial_number`는 고유 품번이고 `is_deleted`는 소프트 삭제 표시 | `work_id`, `serial_number`, `director`, `runtime`, `notes`, `release_date`, `image_url`, `video_url`, `cn_title`, `jp_title`, `cn_story`, `jp_story`, `maker_id`, `label_id`, `series_id`, `create_time`, `update_time`, `is_deleted`, `javtxt_id`, `on_dan`, `zh_tw_title`, `zh_tw_story`, `ko_title`, `ko_story`, `image2_url`, `fanza_video_id`, `fanza_dvd_id`, `duga_id`, `mgs_id` |
| `work_cover_source` | 표지 출처 URL. `work_id`와 `url`을 복합 기본 키로 사용 | `work_id`, `url` |
| `work_fanart` | 스틸컷의 출처 URL, 로컬 파일명, 표시 순서. 스틸컷마다 한 레코드 | `fanart_id`, `work_id`, `position`, `url`, `local_file` |
| `actor` | 남배우 프로필, 메모, 프로필 이미지 | `actor_id`, `birthday`, `height`, `handsome`, `fat`, `notes`, `need_update`, `create_time`, `image_url`, `avatar_locked` |
| `actor_name` | 남배우의 대표 이름, 활동명, 다국어 표기 | `actor_name_id`, `actor_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `zh_tw`, `ko` |
| `actress` | 여배우 프로필, 메모, 이미지, 출처 URL | `actress_id`, `birthday`, `height`, `bust`, `waist`, `hip`, `cup`, `debut_date`, `notes`, `need_update`, `create_time`, `update_time`, `image_urlA`, `image_urlB`, `minnano_url`, `birthplace`, `avatar_locked` |
| `actress_name` | 여배우의 대표 이름, 활동명, 다국어 표기. 이름 리디렉션 지원 | `actress_name_id`, `actress_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `redirect_actress_name_id`, `zh_tw`, `ko` |
| `maker` | 제작사 이름, 별칭, 설명, 로고 URL | `maker_id`, `jp_name`, `aliases`, `detail`, `logo_url` |
| `label` | 레이블 이름, 별칭, 설명 | `label_id`, `jp_name`, `aliases`, `detail` |
| `series` | 시리즈 이름, 별칭, 설명, 관련 시리즈 ID | `series_id`, `cn_name`, `jp_name`, `aliases`, `detail`, `related_series` |
| `prefix_maker_relation` | 품번 접두사와 제작사의 매핑 | `prefix_maker_relation_id`, `prefix`, `maker_id` |
| `tag` | 태그, 유형, 색상, 언어, 설명, 리디렉션 | `tag_id`, `tag_name`, `tag_type_id`, `color`, `redirect_tag_id`, `detail`, `name_language` |
| `tag_type` | 태그 분류, 정렬 순서, 다국어 이름 | `tag_type_id`, `tag_type_name`, `tag_order`, `name_ja`, `name_zh_tw`, `name_ko` |
| `work_actor_relation` | 작품과 남배우의 다대다 관계 | `work_actor_relation_id`, `work_id`, `actor_id` |
| `work_actress_relation` | 작품과 여배우의 다대다 관계 및 작품 내 배역 속성 | `work_actress_relation_id`, `work_id`, `actress_id`, `job`, `age`, `married`, `state` |
| `work_tag_relation` | 작품과 태그의 다대다 관계. 작품과 태그 조합은 고유함 | `work_tag_id`, `work_id`, `tag_id` |
| `db_version` | 공용 데이터베이스의 스키마 버전과 마이그레이션 이력 | `id`, `version`, `applied_at`, `description` |

작품마다 제작사, 레이블, 시리즈를 각각 하나씩 연결할 수 있으며 출연자, 태그, 표지 출처는 여러 개 연결할 수 있습니다. 배우의 이름 레코드는 `actor_id` 또는 `actress_id`로 해당 인물과 연결됩니다. `redirect_actress_name_id`와 `redirect_tag_id`는 각각 같은 테이블의 다른 레코드를 참조합니다. `work_fanart`는 `work_id`로 작품에 연결되며 `local_file`에는 스틸컷 디렉터리 안의 파일명이 저장됩니다.

#### 개인 데이터베이스 `private/private.db`（스키마 버전 2） { #private-database }

| 테이블 | 저장 내용 | 필드 |
| --- | --- | --- |
| `favorite_work` | 즐겨찾는 작품, 관계 복원에 쓰는 품번, 추가 시각 | `favorite_work_id`, `work_id`, `serial_number`, `added_time` |
| `favorite_actress` | 즐겨찾는 여배우, 관계 복원에 쓰는 일본어 이름, 추가 시각 | `favorite_actress_id`, `actress_id`, `jp_name`, `added_time` |
| `love_making` | 성관계 기록. 발생 시각, 평점, 메모 포함 | `love_making_id`, `event_time`, `rating`, `comment`, `create_time`, `update_time` |
| `masturbation` | 자위 기록. 선택 사항인 연결 작품과 시작 시각, 도구, 평점, 메모 포함 | `masturbation_id`, `work_id`, `serial_number`, `start_time`, `tool_name`, `rating`, `comment`, `create_time`, `update_time` |
| `sexual_arousal` | 아침 발기 기록. 발생 시각과 메모 포함 | `sexual_arousal_id`, `arousal_time`, `comment`, `create_time`, `update_time` |

데이터베이스 간 관계는 앱에서 관리합니다. `favorite_work.work_id`와 `masturbation.work_id`는 공용 데이터베이스의 `work.work_id`에, `favorite_actress.actress_id`는 `actress.actress_id`에 대응합니다. 공용 데이터베이스를 교체한 뒤에는 개인 데이터베이스에 저장한 품번을 `work.serial_number`와, 일본어 이름을 `actress_name.jp`와 대조하여 관계를 복원할 수 있습니다. 생성 및 마이그레이션의 시작점은 [데이터베이스 개요](SCHEMA.md)를 참고하세요.

#### 이전 데이터 마이그레이션 및 백업 { #_4 }

1.1.2에서 1.2.4로 업그레이드 할 때 이전 프로그램을 종료하고 이전 프로그램을 백업하십시오 `<程序目录>/data/`그리고 그것을**전체 복사**새로운 데이터 카테고리를 사용할 준비가 되어 있습니다. `<数据目录>/public/public.db`한 층을 넘지 마세요. `data/data/`◆ 휴대용 버전으로 위 표에 복제 `DarkEye/data/`; 표준 모드는 설정에서 실제 카테고리를 확인하고, 프로그램을 종료한 후 마이그레이션할 수 있다. 이미 존재하는 데이터 카테고리는 직접 혼합되지 않고 백업되어야 한다.

오래된 `settings.ini` 로드 구성은 시작 시 새로운로 변환됩니다 `Paths/Version=2` 규칙: 원래 `data/` 전면이 제거되고 새로운 상대방 경로는 데이터 카테고리로 뿌리 내리고 절대적인 경로는 변하지 않습니다. 다른 오래된 사용자 정의 상대방 경로는 프로그램 카테고리를 기반으로 하는 절대적인 경로로 전환됩니다.**이 단계는 외부 파일을 이동하지 않고 구성만 조정하는 것입니다.**따라서 이전 카테고리에서 이동하기 전에 사용자 정의 경로를 확인해야 한다. 데이터베이스 호환성은 특정 버전으로 설정되어 있으며, 복귀 절차 이전에 백업되어야 합니다.

이전하기 전에 앱을 종료합니다. SQLite가 쓰는 동안 `.db-wal`과 `.db-shm`이 생길 수 있으므로 실행 중에는 앱의 백업 기능을 사용합니다. [백업 및 복원](#backup-restore)을 참조하세요.

휴대용 버전 업그레이드 중 유지 `data/` 그리고 이미 `portable.ini`프로그램 부분만 대체할 수 있으며, 동일한 데이터 세트를 동시에 사용할 수 있는 여러 버전을 실행하지 마십시오.[양 플랫폼 컴파일 및 패키징](cross-platform-packaging.md)。

## 백업 및 복원 { #backup-restore }

설정의 데이터베이스 페이지에서 백업 범위를 선택합니다.

| 유형 | 내용 및 복원 방법 |
| --- | --- |
| 공개 데이터베이스 전체 백업 | 공개 DB와 표지, 스틸컷, 인물 이미지를 저장합니다. 전체 복원 시 스냅샷의 `meta.json`을 선택합니다 |
| 공개 데이터베이스 간편 백업 | 공개 DB만 저장합니다. 간편 복원 시 백업의 `.db` 파일을 선택합니다 |
| 비공개 데이터베이스 백업 | 비공개 DB만 저장합니다. 복원 시 백업의 `.db` 파일을 선택합니다 |

전체 데이터를 이전하려면 앱을 종료하고 데이터 디렉터리를 복사합니다. 설정에서 외부 경로를 지정한 DB와 이미지도 별도로 백업합니다. 앱이 실행 중일 때는 SQLite의 WAL 등 부속 파일이 있을 수 있으므로 앱의 백업 기능을 사용하세요. 공개 DB를 교체한 후 즐겨찾기 연결 등이 달라지면 공개 DB와 비공개 DB 사이의 연결을 재구성할 수 있습니다.

### WebDAV 백업 { #webdav-backup }

같은 설정 페이지에서 WebDAV를 켜고 `Profile`, `Base URL`, `Remote Root`를 입력합니다. 자격 증명을 저장한 뒤 연결을 테스트합니다. 백업 후 자동 업로드를 켜거나 최근 로컬 백업을 수동으로 업로드할 수 있습니다. 원격 백업을 조회할 수 있으며, 클라우드에서 복원하면 현재 공개 DB를 덮어씁니다.

자격 증명은 Windows 자격 증명 관리자 또는 macOS 키체인에 저장됩니다. 키체인은 접근 권한을 요청할 수 있습니다. 데이터 디렉터리를 복사하거나 기기를 바꾼 뒤 대상 시스템에 자격 증명이 없으면 다시 저장하세요.

## 데이터 & 프라이버시) { #data-privacy }

- DarkEye는 기본적으로 로컬로 운영되며 데이터베이스 내용이나 커버 사진과 같은 데이터를 개발자 통제된 서버에 적극적으로 업로드하지 않습니다.
- 프로그램 실행으로 생성되는 로그, 캐시 등의 파일에는 다음과 같은 내용이 포함될 수 있습니다.
  - 방문 사이트 URL
  - 로컬 파일 경로
  - 데이터 필드 (예: 작품 제목, 배우 이름 등)
- 공유된 로그나 촬영을 하기 전에 개인 정보와 민감한 정보를 포함하는지 여부를 직접 확인하세요.

## 파일 및 웹 액세스 { #_5 }

- 이 프로그램은 다음과 같은 유형의 지역 리소스를 읽습니다:
  - `public/` 및 `private/`의 데이터 파일과 이미지, 그리고 로드 구성에 의해 지정된 외부 위치가 현재 데이터 카테고리 아래;
  - 프로파일 및 캐시 카테고리 (`settings.ini`, 로그 파일 등)
- 데스크톱 앱은 Qt HTTP Server로 브라우저 확장 프로그램의 수집 요청을 받으며 기본 주소는 `127.0.0.1:56789`입니다. 외부 수집 브리지의 기본 주소는 `127.0.0.1:56790`입니다. [수집 HTTP API](http-api.md)를 참조하세요.
