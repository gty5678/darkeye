# DarkEye 데이터베이스 개요 { #darkeye-schema }

데스크톱 앱은 Qt SQL로 두 개의 SQLite 데이터베이스를 엽니다. 기본 경로는 데이터 디렉터리를 기준으로 합니다. 자세한 내용은 [데이터 및 보안](security.md)을 참조하세요.

| 데이터베이스 | 역할 |
| --- | --- |
| `public/public.db` | 작품, 배우, 태그, 제작사, 레이블 및 관계 메타데이터 |
| `private/private.db` | 즐겨찾기, 개인 기록 등 사용자 데이터 |

## 두 데이터베이스 간 연결 { #cross-database }

일반적인 읽기와 쓰기는 각 DB의 연결과 Repository를 사용합니다. 두 DB에 접근해야 할 때는 작업을 실행하는 연결에서 `ATTACH DATABASE`를 일시적으로 사용합니다. 예를 들어 유지 보수 서비스는 관계를 다시 만들 때 비공개 DB를 `private_db`로 연결합니다. 관계는 앱에서 관리하며, 공개 DB를 바꾼 뒤에는 품번과 일본어 이름으로 다시 연결할 수 있습니다.

## 초기화 및 마이그레이션 { #schema-migrations }

공개 DB는 `initPublicTable.sql`, 비공개 DB는 `initPrivateTable.sql`로 초기화합니다. 시작 시 `SchemaManager`가 DB 종류, 버전 및 현재 구조에 맞추어 마이그레이션을 적용합니다. 현재 스키마를 확인할 때는 표지 출처 테이블이 정의된 `public/v2-v3/work-cover-source.sql` 등의 마이그레이션도 확인하세요.

구현은 [SQL 리소스 목록](https://github.com/gty5678/darkeye/blob/main/resources/database_sql.qrc)과 [SchemaManager](https://github.com/gty5678/darkeye/blob/main/libs/database/src/database/SchemaManager.cpp)에 있습니다. 작업 절차는 [백업 및 복원](security.md#backup-restore)을 참조하세요.
