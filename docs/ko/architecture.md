# DarkEye C++ 아키텍처 { #darkeye-c }

## 기술  ⁇ { #_1 }

| 분류 | 현재 실현 |
| --- | --- |
| 언어와 구성 | C++20、CMake 3.25+、Ninja、MSVC 2022、vcpkg manifest |
| GUI | Qt 6.12.0：Widgets、QRhi、Qt SQL |
| 데이터 | SQLite 공공서비스와 개인서비스, Qt SQL 액세스 기반 |
| 지역 통신 | Qt HttpServer, 기본은 단지 듣기 `127.0.0.1:56789`  |
| 외부 수집 | 선택 가능한 Collector 프로세스 및 HTTP JSON 클라이언트, 기본 포트 56790 |
| 관계 차트 | 저장/회담, 파워추진 시뮬레이션, QRhi 렌더링, MSDF 문자 그래프 |
| 공개 | CMake 설치, Qt 배포 스크립트, vcpkg |

## 분배와 의존 { #_2 }

```text
apps/desktop (Darkeye.exe)
        │
        ├── libs/ui ──────────────── 页面、编辑器、对话框和导航
        ├── libs/darkeye_ui ──────── 主题、布局、通用视觉组件
        │
        ├── libs/bridge ──────────── 桌面本地 HTTP API
        ├── libs/services ────────── 采集客户端与调度、采集持久化、同步、翻译、更新、视频库维护
        ├── libs/graph_view ──────── 关系图视图、仿真和 QRhi 渲染
        │        └── libs/graph ──── 图数据、仓储和图会话
        │
        ├── libs/database ────────── SQLite、仓储、备份、维护和 WebDAV
        ├── libs/domain ──────────── 领域模型与番号解析
        ├── libs/resources ───────── 共享 Qt 资源与初始化
        ├── libs/gui_utils ───────── 图像、颜色与媒体工具
        └── libs/infra ───────────── 路径、持久化设置、日志与基础工具，仅依赖 Qt Core
```

`libs/darkeye_ui`는 복제 가능한 디자인 시스템이며, DarkEye의 비즈니스 페이지에 대한 책임은 `libs/ui`입니다.
`libs/graph`는 렌더에 의존하지 않으며, `libs/graph_view`은 차트 회의를 Qt 그래픽 시각으로 조정하여 개별적으로 테스트 할 수 있습니다.
그래프 데이터와 염색 논리

## 응용 프로그램 시작 { #_3 }

`apps/desktop/main.cpp`은 `darkeye::Application`를 만들었습니다.

1. `settings::Paths`는 실행에 필요한 카테고리를 생성하고, `settings::ensureDefaults`은 기본 설정을 보완합니다.
2. `DatabaseManager`는 공개 및 개인 SQLite 데이터베이스를 열고 초기화합니다.
3. `ThemeService`는 주제를 읽고 적용하고, 그 후 `MainWindow`, `LocalApiServer` 및 선택 가능한 `ManagedCollector`를 만들 수 있습니다.
4. 첫 번째 사용 프로토콜을 받아들인 후 주 창을 표시하고 미리 열 `ForceViewRhiWidget` 그래픽 랜더
5. Qt 이벤트 순환이 시작되면 로컬 API는 `127.0.0.1:56789`를 듣게 됩니다. 애플리케이션은 설정에 따라 Collector을 시작, 업데이트를 확인하고, 선택 가능한 로컬 `llama-server`를 사용합니다.

프로그램 종료 시 로컬 API, 콜렉터 및 관리되는 `llama-server`를 중지하고 로그 서비스를 종료합니다.

## 데스크톱 인터페이스 및 기능 입구 { #_4 }

`MainWindow`는 분할 화면 작업 영역 관리 태그를 사용하여 필요에 따라 페이지를 생성합니다. Ctrl/Cmd+P 명령어 패널을 열습니다.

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
| 설정 | 테마, 비디오, 단축키, 수집, NFO, 번역, 데이터베이스 및 백업 |

페이지 사이에 Qt 신호를 전달하는  ⁇ 을 열고 자세한  ⁇ 을 편집  ⁇  데이터를 변경한  ⁇ 과 같은 이벤트를 합니다.
역사 기록, 주제를 전환하고 페이지 간 업데이트, 페이지는 다른 페이지의 구현에 직접 의존하지 않습니다.

## 데이터 수집 및 로컬 API { #api }

```text
浏览器扩展 / 本机工具
          │ HTTP（127.0.0.1:56789）
          ▼
LocalApiServer ── Qt 信号 ──► MainWindow / CrawlerScheduler
                                      │
                                      ▼
                       CollectorClient（선택 사항, 127.0.0.1:56790）
                                      │ JSON
                                      ▼
                       CrawlerPersistenceService ──► SQLite 与图片资源
```

`LocalApiServer`은 현지 검사를 제공하고, 제출 및 확장 알림을 수집합니다. `CrawlerScheduler`는 순차, 일시 중지, 취소 및 실행 결과를 처리합니다.
`CollectorClient`는 설정에 따라 외부 정보 보완 서비스를 호출합니다. 기본값은 독립 실행되는 Mosaic Bridge입니다. Mosaic 소스는 `apps/mosaic`에 있으며, 배포할 때 별도로 빌드한 실행 파일을 DarkEye에 포함합니다.
매개 변수, 응답 및 포트 참조[HTTP 인터페이스를 수집](http-api.md)。

데이터베이스는 `DatabaseManager`에서 관리되는 공중 및 민간 연결물이다.
데이터베이스 모듈은 동시에 트랜잭션, 아키텍처 스크립트, 스카이프, 유지보수, CSV 및 WebDAV 백업 서비스를 제공합니다.
`settings::Paths`가 경로를 확인합니다. 표준 모드는 OS 사용자 데이터 디렉터리를, 포터블 모드는 `portable.ini`를 사용합니다. [데이터 저장 위치](security.md)를 참조하세요. [데이터베이스 개요](SCHEMA.md)를 참조하세요.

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

## 관계 그래프 { #_6 }

관계 차트는 두 층으로 구성되어 있습니다.

- `libs/graph`: 데이터 읽기, 차트 저장, 스토리지 및 시각 회의를 유지하며 전체 차트, 중앙 노트 주변 영역과 필터링 조건을 담당합니다.
- `libs/graph_view`: 물리, 포크 트리, 노트/변 렌더링, 이미지 커버 및 QRhi 소부품

`GraphViewWidget`는 `GraphManager`와 `GraphViewSession`의 데이터를 수신하여 전체 그래프, 중앙 노트 주변 영역을 표시합니다.
컬렉션 스리프 또는 테스트 지도. 랜더 레이어는 `msdfgen`와 FreeType를 사용하여 문자 집합을 생성하고 Qt의 그래픽이 실행될 때 필요한 DLL를 배치합니다.

## 작업 공간 라우팅 및 수명 주기 { #workspace-routing }

`MainWindow`는 MyADS의 `WorkspaceWidget`을 사용합니다.

`MainWindow::ensurePage`는 QPointer를 로우트로 저장하고; `navigateTo`는 페이지가 활동 창에 들어가거나 이미 있는 내용을 위치로 설정합니다.
로딩 형태의 예:

| 경로 | 페이지 |
| --- | --- |
| home / mutiwork / shelf | 작품 전시실, 평판 탐색 및 DVD 탐색 |
| actress / actor | 여자 배우와 남자 배우 |
| chart | 통계표 |
| library_overview / top_actresses / record_heatmap | 쿠바의 개요, 가장 좋아하는 여배우, 개인 기록 열망, 독립적으로 오픈 및 스톱 |
| inbox / av | 미션 수집 및 암흑계 지식 저장소 |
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
메인 윈도우에서 캐시를 즉시 제거하여 deleteLater을 실행하기 전에 다시 열고 재사용해야 할 페이지를 피합니다.
이동, 분할 화면, 배치 복귀는 이 종료 신호를 내리지 않습니다.

유체 ID를 사용해서 영구적으로 복원하여 편집자가 제출하지 않은 표를 저장하지 않습니다. 목록 스리너 상태는 열린 페이지의 사례와 함께 유지됩니다. 다시 시작하면 기본 스리너를 다시 로드합니다.

## 국경을 공개 { #_7 }

CMake Install은 데스크톱 프로그램을 배포하고, `config/`와 `avwiki/`를 실행하며, 개발 데이터와 휴대용 표시기를 생성하지 않습니다.
Windows에서 구축된 후 `windeployqt` 배포 개발을 실행하기 위해 필요한 Qt 파일을 사용합니다; `cmake --install`은 또한 수집합니다.
msdfgen, FreeType 등을 실행할 때 의존합니다.[개발 준비](development.md)。
