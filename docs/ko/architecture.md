# DarkEye C++ 아키텍처 { #darkeye-c }

## 기술  ⁇ { #_1 }

| 분류 | 현재 실현 |
| --- | --- |
| 언어와 구성 | C++20, CMake 3.25+, Ninja, vcpkg 매니페스트. Windows x64는 MSVC, macOS arm64는 Apple Clang 사용 |
| GUI | Qt 6.12.0+의 Widgets, Qt SQL, Multimedia. QRhi는 Qt Gui 비공개 API 사용 |
| 데이터 | SQLite 공공서비스와 개인서비스, Qt SQL 액세스 기반 |
| 지역 통신 | Qt HttpServer, 기본은 단지 듣기 `127.0.0.1:56789`  |
| 외부 수집 | 독립 Mosaic Bridge. 기본 주소는 `127.0.0.1:56790`이며 SSE와 HTTP로 브라우저 확장 프로그램과 통신 |
| 관계 차트 | 저장/회담, 파워추진 시뮬레이션, QRhi 렌더링, MSDF 문자 그래프 |
| 공개 | CMake 설치와 Qt 런타임 배치. `tools/package.py`가 배포 및 업데이트 패키지 생성 |

## 분배와 의존 { #_2 }

화살표는 주요 CMake 종속성을 나타냅니다. Qt와 일부 공통 종속성은 생략했습니다.

```text
apps/desktop · Darkeye
  ├─→ libs/ui
  │     ├─→ darkeye_ui
  │     ├─→ MyADS (libs/ui/layouts/myads)
  │     ├─→ mdedit (MdEdit::Editor)
  │     ├─→ cover_maker
  │     ├─→ dvd_scene ─→ render3d
  │     └─→ graph_view ─→ graph
  ├─→ libs/bridge
  └─→ libs/services ─→ database ─→ domain, infra
```

`apps/desktop`은 `Application`, `MainWindow`, 플랫폼별 창 통합을 포함합니다. Windows에서는 `Darkeye.exe`, macOS에서는 `Darkeye.app`을 생성합니다.

`libs/ui`는 기능 페이지, MyADS 작업 공간, 탐색 기능을 제공하고 `libs/darkeye_ui`는 테마와 공용 컨트롤을 제공합니다. 지식 베이스 페이지는 `libs/mdedit`의 경량 편집기를 사용하며 오프라인 도움말은 함께 배포되는 Markdown 문서를 읽습니다. MdEdit 전체 버전은 `apps/mdedit`에서 별도로 빌드합니다.

`libs/graph_view`는 `libs/graph` 세션을 사용해 관계 그래프를 그립니다. DVD 보기는 `libs/dvd_scene`을 사용하고 `libs/render3d`가 glTF 모델을 로드해 책장을 렌더링합니다. `libs/cover_maker`는 표지 편집, 합성, 초해상도 처리를 담당합니다.

`libs/resources`는 공용 Qt 리소스를, `libs/gui_utils`는 이미지 및 미디어 도구를 제공합니다. `libs/infra`는 Qt Core로 경로, 설정, 로그를 관리합니다.

## 응용 프로그램 시작 { #_3 }

1. `Application`이 Qt 리소스와 표시 언어를 초기화하고 실행 인수를 해석합니다. `settings::Paths`가 실행 디렉터리를 준비하고 `settings::ensureDefaults`가 기본값을 채운 뒤 로그를 초기화합니다.
2. `DatabaseManager`가 공개 및 개인 SQLite 데이터베이스를 열고 초기화합니다. 이어서 테마를 적용합니다.
3. `DesktopRuntime`, `MainWindow`, `LocalApiServer`를 만들고 수집 및 UI 이벤트를 연결합니다. 창을 표시하고 DVD 장면과 관계 그래프의 QRhi 렌더링을 준비합니다.
4. Qt 이벤트 루프가 시작되면 로컬 API를 열고 설정에 따라 Collector, `llama-server`, 표지 초해상도 서비스, 자동 업데이트 확인을 지연 실행합니다.

종료 시 로컬 API를 중지하고 미완료 작업을 유지한 채 스케줄러를 일시 정지합니다. Collector와 관리 중인 `llama-server`를 중지한 뒤 데이터베이스 연결을 해제하기 전에 창과 런타임을 제거합니다.

## 데스크톱 인터페이스 및 기능 입구 { #_4 }

`MainWindow`는 창, 테마, 탐색 모음, 단축키 및 대화 상자를 관리합니다. Ctrl/Cmd+P로 명령 패널을 엽니다.

| 입구 | 주요 페이지/책임 |
| --- | --- |
| 작품 전시관 | 실제 상점 래프로 방식으로 무작위로 추출된 작품 표면을 표시합니다. |
| 평판 탐색 |  `WorkPage`: 저작물을 검색, 조건 검색, 세부 사항 및 편집을 점프합니다. |
| 여배우, 남배우 | 목록, 세부사항 및 편집 페이지 |
| 관리 | 작품 등록, 레이블/영화상사/판매자/시리즈 관리, 대량 처리, 자료 수집, 재활용 스테이션 |
| 쿠바 개요, 가장 좋아하는 여배우들, 개인 기록 열차 차트, 통계 | 쿠바의 수, 개인 선호도, 개인 기록 및 통계표. |
| 관계 차트 |  `ForceDirectPage`작품/인물 관련 검색어: |
| DVD 탐색·스틸컷 | DVD 책장, 작품 상세 정보, 스틸컷 미리보기 창. |
| 임무 수집 |  `InboxPage`: 순서 상태를 수집하고 처리합니다. |
| 출신지 분포, 오프라인 도움말 | 여배우 출신지 지도와 포함된 문서 |
| 설정 | 테마, 비디오, 단축키, 수집, NFO, 번역, 데이터베이스 및 백업 |

`PageRegistry`는 `PageDescriptor`에 제목, 팩터리, 명령 표시 여부와 복원 조건을 등록합니다. 인물 및 참조 저장소를 통해 리디렉션을 확인합니다.

앱이 유일한 `DesktopRuntime`을 소유하고 `MainWindow`에 참조로 전달합니다. 테스트와 데모에서는 호출자가 소유합니다.

`PageRegistry::resolve`가 경로 형식과 복원 가능 여부를 판단하고 페이지를 만들 때 대상의 존재를 확인합니다. `CoverSourceDraft`는 저장된 출처와 직접 편집한 출처, 저장 대기 중인 수집 출처를 구분합니다. `WorkRepository::Update`는 변경 내용과 예상 이전 값을 분리합니다. 양식 저장 후에는 현재 프로세스에서 기록한 해시가 일치하고 참조가 없는 관리 이미지만 자동 삭제합니다. 출처가 불분명한 파일은 보존하고 경고합니다.

`DesktopRuntime`은 공유 `GraphManager`를 소유하고 데이터베이스 커밋 알림을 받습니다. 각 페이지는 자체 그래프 세션을 관리하며 필요할 때 데이터를 불러옵니다. `darkeye_services`는 `crawler`를 유지하고 나머지 서비스를 `collection`, `capture`, `media`, `graph`, `external`로 분류합니다.

`DataChangeNotifier`는 저장된 변경을 모아 초기화된 페이지를 갱신합니다. 관계 그래프는 작품 ID별 증분 갱신도 지원합니다.

## 데이터 수집 및 로컬 API { #api }

```text
브라우저 확장 프로그램 / 로컬 도구
  │ HTTP 또는 Mosaic을 통한 전달
  ▼
LocalApiServer (127.0.0.1:56789)
  │ Qt 시그널을 받아 CaptureCoordinator에서 대기열에 추가
  ▼
CrawlerScheduler
  ├─↔ CollectorClient
  │      ↕ HTTP 요청 / JSON 응답
  │    Mosaic Bridge (127.0.0.1:56790)
  │      ↕ SSE 명령 / HTTP 콜백
  │    Chrome / Firefox 확장 프로그램
  │
  └─→ 수집 결과 ─→ CrawlerPersistenceService ─→ 공개 SQLite 데이터베이스 + 이미지
```

`LocalApiServer`는 등록 여부 확인, 수집 요청, 확장 프로그램 알림을 처리합니다. `CaptureCoordinator`가 수집 요청을 `CrawlerScheduler`에 전달하면 `CollectorClient`가 Mosaic을 호출합니다. 수집 결과는 `CrawlerPersistenceService`가 저장합니다. 등록 확인은 공개 데이터베이스를 바로 조회하고 알림은 메인 창에서 처리합니다.

Mosaic 소스는 `apps/mosaic`에 있으며 릴리스 과정에서 별도로 빌드합니다. 포트, 요청, 응답은 [수집용 HTTP API](http-api.md)를 참고하세요.

데이터베이스는 `DatabaseManager`에서 관리되는 공중 및 민간 연결물이다.
데이터베이스 모듈은 동시에 트랜잭션, 아키텍처 스크립트, 스카이프, 유지보수, CSV 및 WebDAV 백업 서비스를 제공합니다.
`settings::Paths`가 경로를 확인합니다. 표준 모드는 OS 사용자 데이터 디렉터리를, 포터블 모드는 `portable.ini`를 사용합니다. [디렉터리 및 데이터](development.md#runtime-data)를 참고하세요.

### 데이터 액세스 모델 { #_5 }

C++ 버전은 Qt SQL, Repository, 서비스 계층과 짧은 트랜잭션을 사용합니다.

- ** Repository ** 포지션은 작품, 인물, 참고자료, 개인 데이터 등의 영역에서 문의하고 작성하는 것입니다. 페이지와 대화 상자는 우선적으로 호출됩니다.
  영역 인터페이스, 새로운 비즈니스에 대한 헐벗은 SQL 또는 일반 데이터베이스 보조 기능이 추가되지 않습니다.
- ** 서비스 계층 ** 조직은 지속성, 동기화, 대량 처리 및 유지보수 등의 사용 사례를 수집합니다.
  모든 운영의 성공, 실패 및 일관성의 경계를 정의해야 합니다.
- ** 업무 **은 가능한 한 짧고 원자 사업을 포함하는 것으로 작성되어야 합니다. `Transaction`는 제출되지 않은 경우 자동으로 돌아갑니다; Repository를 통해
  원자 조작은 각각의 Repository의 개별적인 제출에 의존하지 않고 동일한 연결과 동일한 작업을 공유해야 한다.
- ** 직접 Qt SQL **는 데이터베이스 인프라 (DB) 를 구축 / 이동, 백업, 복원, 유지)
  또는 Qt Model을 읽는 것이 꼭 필요한 경우도 있습니다. 새로운 UI 비즈니스 코드는 `QSqlQuery`를 직접 구성해서는 안 됩니다.
- ** 스레드와 연결 **: `QSqlDatabase` 스레드로는 사용할 수 없습니다.
  `SqliteConnection`; 메인 스레드 연결은 작업 스레드에 전달되지 않습니다. SQLite의 WAL, 외键 제한 및 busy timeout
  `SqliteConnection` 통합 구성

SQLite은 동일한 물리 데이터베이스에 한 명의 작성자를 허용합니다. 실행 지표가 사용가능한 글쓰기를 확인하면 물리적 데이터베이스별 분할을 추가할 수 있습니다.
로컬 코디네이터가 문자만 순차적으로 작성하고, 읽기 유지 및 문자열의 개인 연결을 사용한다. 모든 데이터베이스를 전체 FIFO 행렬로 순차적으로 만들 수 없습니다.
임무를 수행하고, 순서열을 업무의 일관성을 대체하는 대안으로 삼을 수 없습니다.

`ReferenceBatchService`는 분류 및 제작사 접두사 일괄 편집을 한 트랜잭션에 저장합니다. 커밋에 성공한 뒤에만 변경을 알립니다. `DataQualityRepository`는 데이터 품질 검사 쿼리를 담당합니다.

### 작품 편집과 이미지 복구

작품 편집 화면은 표지, 스틸 이미지, 연관 ID와 표지 출처를 `saveWorkEdit`에 전달합니다. 서비스는 새 이미지 파일을 저장한 뒤 작품 저장소에서 변경 사항을 커밋합니다. 이전 파일을 정리하지 못하면 경고를 반환합니다.

공개 데이터베이스 옆의 `.darkeye-op-*` 디렉터리에 스냅샷 복원과 사용자 제작 표지 저장에 필요한 작업 기록을 보관합니다. 설정의 이미지 일관성 검사는 누락된 파일, 참조를 찾지 못한 이미지, 확인이 필요한 작업 기록을 읽기 전용으로 표시합니다. 관계 그래프 작업 스레드는 `SqliteConnection`으로 읽기 전용 연결을 엽니다.

## 관계 그래프 { #_6 }

관계 차트는 두 층으로 구성되어 있습니다.

- `libs/graph`: 데이터 읽기, 차트 저장, 스토리지 및 시각 회의를 유지하며 전체 차트, 중앙 노트 주변 영역과 필터링 조건을 담당합니다.
- `libs/graph_view`: 물리, 포크 트리, 노트/변 렌더링, 이미지 커버 및 QRhi 소부품

`GraphViewWidget`는 `GraphManager`와 `GraphViewSession`의 데이터를 수신하여 전체 그래프, 중앙 노트 주변 영역을 표시합니다.
컬렉션 스리프 또는 테스트 지도. 랜더 레이어는 `msdfgen`와 FreeType를 사용하여 문자 집합을 생성하고 Qt의 그래픽이 실행될 때 필요한 DLL를 배치합니다.

## 작업 공간 라우팅 및 수명 주기 { #workspace-routing }

`MainWindow`는 MyADS의 `WorkspaceWidget`을 사용합니다.

`PageRegistry`는 `SelectionProvider`와 `SelectionConsumer`를 등록합니다. 탭을 이동할 때는 구독을 유지하고 닫을 때는 즉시 해제합니다. `WorkspaceContext`는 관계 그래프와 타임라인이 참조하는 선택 항목을 각각 추적합니다. DVD 선택은 연동된 인물 상세 탭에만 반영됩니다.

`WorkspaceController`는 콘텐츠 ID별로 `QPointer`를 캐시하고 탐색 기록, 기본 및 사용자 작업 공간과 지연 저장을 관리합니다. 기존 탭을 먼저 활성화하고 새 탭은 활성 창에 엽니다. 사이드바가 활성화된 경우 루트 창을 사용합니다.
로딩 형태의 예:

| 경로 | 페이지 |
| --- | --- |
| home / mutiwork / shelf | 작품 전시실, 평판 탐색 및 DVD 탐색 |
| actress / actor | 여자 배우와 남자 배우 |
| chart | 통계표 |
| library_overview / top_actresses / record_heatmap | 쿠바의 개요, 가장 좋아하는 여배우, 개인 기록 열망, 독립적으로 오픈 및 스톱 |
| inbox / av | 미션 수집 및 암흑계 지식 저장소 |
| actress_birthplace / help | 출신지 분포, 오프라인 도움말 |
| actress_detail/ID | 독립 여성 |
| actor_works/ID | DVD에서 남자친구들의 작품들을 볼 수 있습니다 |
| work_detail/ID / work_edit/ID | 3D 책상 상자에서 작품을 배치 / 독립작품을 편집 |
| modify_actress/ID / modify_actor/ID | 독립적인 인물 편집 |
| local_graph | 포커스 및 필터링으로 업데이트된 동적 관계 차트 |
| timeline / work_filters | 작업 시간축 및 작업 필터 |
| tag/ID | 라벨 작품의 시각 |
| maker/ID / label/ID / series/ID / director/ENCODED_NAME | DVD에서 작품들을 검색 |
| search/ENCODED_QUERY | 전체 검색 결과, 지원 계속 로드 |
| manage_* | 분산 후 관리 기능 |

PaneWidget::contentClosed은 실제로 성공적으로 종료된 후만 발급되고 WorkspaceWidget을 통해 전송됩니다.
컨트롤러는 캐시와 데이터 구독을 즉시 제거하여 `deleteLater()` 대기 중인 페이지를 다시 사용하지 않습니다.
이동과 분할 시 페이지가 유지됩니다. 레이아웃 복원 시에는 새 레이아웃에서 빠진 콘텐츠만 닫힘 알림을 받습니다.

유체 ID를 사용해서 영구적으로 복원하여 편집자가 제출하지 않은 표를 저장하지 않습니다. 목록 스리너 상태는 열린 페이지의 사례와 함께 유지됩니다. 다시 시작하면 기본 스리너를 다시 로드합니다.

작업 공간 배치와 복원 가능한 탭 정보는 사용자 데이터 디렉터리의 `workspace-v2.json`에 저장됩니다.

## 국경을 공개 { #_7 }

CMake Install은 데스크톱 앱과 Qt 런타임 종속성, `config/`, 지식 베이스 초기 데이터 `avwiki/`, 오프라인 문서 `docs/`를 배치합니다. 표준 및 휴대용 배포 구조는 릴리스 과정에서 구성합니다.

`tools/package.py`는 Windows x64용 7z / EXE, macOS arm64용 ZIP / DMG, 플랫폼별 자동 업데이트 패키지와 `latest.json`을 생성합니다. Mosaic은 별도로 빌드해 포함합니다. [개발, 빌드 및 릴리스](development.md#packaging-options)를 참고하세요.
