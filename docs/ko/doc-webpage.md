# 문서 사이트 { #_1 }

DarkEye 문서 사이트는 MkDocs와 Material 테마로 생성합니다. Markdown을 수정한 뒤 `uv run mkdocs gh-deploy`로 빌드하고 게시합니다.

## 1. 파일과 사이트 위치 { #1 }

| 항목 | 저장소 내 경로 또는 주소 |
| --- | --- |
| 문서 원본 | `docs/zh/`, `docs/zh-TW/`, `docs/ja/`, `docs/ko/`에 이름이 같은 Markdown 파일을 두고 이미지는 `docs/resources/`에서 공유합니다. 같은 문서는 앱의 도움말 탭에서 오프라인으로 볼 수 있습니다. |
| 이 페이지 | `docs/ko/doc-webpage.md` |
| 사이트 이름, 메뉴, 테마 설정 | `mkdocs.yml` |
| Python 문서 의존성 | `requirements-docs.txt` |
| 게시 브랜치 | `gh-pages`. `mkdocs gh-deploy`가 생성하고 푸시합니다. |
| 로컬 빌드 결과물 | `site/`. Git 추적 대상에서 제외됩니다. |
| 온라인 문서 홈 | <https://gty5678.github.io/darkeye/> |
| 이 페이지의 게시 주소 | <https://gty5678.github.io/darkeye/doc-webpage/> |

아래 명령은 `mkdocs.yml`이 있는 저장소 루트에서 실행합니다.

## 2. 문서 환경 설정 { #2 }

uv와 Git이 필요합니다. Qt 설치나 C++ 컴파일은 필요하지 않습니다.

아직 설치하지 않았다면 uv를 설치합니다.

### macOS

```bash
curl -LsSf https://astral.sh/uv/install.sh | sh
```

### Windows PowerShell

```powershell
powershell -ExecutionPolicy ByPass -c "irm https://astral.sh/uv/install.ps1 | iex"
```

설치 후 터미널을 다시 열고, 저장소 루트에서 가상 환경을 만든 다음 문서 의존성을 설치합니다.

```bash
uv venv --python 3.13
uv pip install -r requirements-docs.txt
```

위 명령은 저장소 루트의 `.venv`를 사용합니다. 이후에는 `uv run`으로 실행하면 됩니다. 가상 환경은 커밋에서 제외하세요.

## 3. 편집, 미리보기 및 빌드 { #3 }

`docs/`에 있는 Markdown을 편집합니다. 페이지를 추가할 때는 `mkdocs.yml`의 `nav`에도 등록합니다.

```yaml
nav:
  - 文档与网页: doc-webpage.md
```

경로는 `docs/` 기준의 상대 경로이며 콜론 뒤에 공백을 넣습니다. 기존 메뉴 항목은 그대로 둡니다.

로컬 미리보기를 시작합니다.

```bash
uv run mkdocs serve
```

브라우저에서 <http://127.0.0.1:8000/>을 엽니다. 파일을 저장하면 페이지가 자동으로 새로고침됩니다. 종료하려면 터미널에서 `Ctrl+C`를 누릅니다.

설정과 링크를 엄격하게 검사하려면 다음 명령을 실행합니다.

```bash
uv run mkdocs build --strict
```

빌드 결과는 `site/`에 저장됩니다. 엄격 모드에서는 경고도 오류로 처리합니다. 일반 게시에서도 출력의 경고를 확인하세요.

## 4. 푸시와 게시 { #4 }

현재 브랜치와 변경 범위를 확인합니다.

```bash
git branch --show-current
git status --short
git diff -- docs/ko/doc-webpage.md mkdocs.yml
```

이 페이지와 메뉴 설정을 커밋하는 예입니다.

```bash
git add docs/ko/doc-webpage.md mkdocs.yml
git commit -m "docs: add documentation website guide"
git push origin HEAD
```

실제로 수정한 파일을 `git add`에 지정합니다. 위에서는 문서 원본을 푸시합니다. 사이트를 게시하려면 아래 명령을 실행합니다.

```bash
uv run mkdocs gh-deploy
```

현재 작업 트리에서 사이트를 빌드한 결과를 `gh-pages`에 커밋하고 `origin`에 푸시합니다. 게시 전에 변경 범위와 푸시 권한을 확인하세요. `site/`를 직접 커밋하거나 브랜치를 바꿀 필요는 없습니다.

GitHub의 **Settings → Pages → Build and deployment → Source**에서 **Deploy from a branch**를 선택합니다. 브랜치는 **`gh-pages`**, 폴더는 **`/ (root)`**를 지정합니다.

GitHub Pages가 갱신되면 [온라인 문서](https://gty5678.github.io/darkeye/)를 확인합니다. 예전 페이지가 계속 보이면 브라우저에서 강력 새로고침을 해 보세요.

## 5. 다국어 문서 { #5 }

`docs/zh/usage.md`를 원본으로, 변경 사항을 `docs/zh-TW/usage.md`, `docs/ja/usage.md`, `docs/ko/usage.md`에 반영합니다. 원본과 번역을 함께 커밋합니다. 새 페이지를 추가할 때는 `mkdocs.yml`의 `nav_translations`에 각 언어의 제목도 추가합니다.

GitHub Pages의 `/darkeye/`를 기준으로 간체 중국어는 루트, 번체 중국어는 `/zh-TW/`, 일본어는 `/ja/`, 한국어는 `/ko/`에 게시됩니다. 번역이 없는 페이지에는 간체 중국어 원문이 표시됩니다.

상대 링크에는 `usage.md`처럼 원본 파일 이름을 사용합니다. 스크린샷은 `resources/`에서 공유할 수 있습니다. 번역할 때는 명령, 코드 식별자, URL, 제목 앵커를 유지하세요.

## 6. 자주 묻는 질문 { #6 }

- **`mkdocs`를 찾을 수 없음**. 저장소 루트에 `.venv`가 있는지 확인하고 `uv pip install -r requirements-docs.txt`를 다시 실행합니다.
- **로컬 포트가 사용 중**. `uv run mkdocs serve -a 127.0.0.1:8001`을 실행한 뒤 <http://127.0.0.1:8001/>을 엽니다.
- **페이지가 메뉴에 표시되지 않음**. `mkdocs.yml`의 `nav`에 페이지가 있는지, 파일 이름의 대소문자가 맞는지 확인합니다.
- **원본을 푸시했는데 사이트가 갱신되지 않음**. `uv run mkdocs gh-deploy`를 실행하고 Pages의 게시 위치가 `gh-pages`의 루트인지 확인합니다.
- **게시 실패**. 빌드 오류는 설정과 문서를, 푸시 오류는 `origin` URL과 SSH / HTTPS 인증, 저장소 쓰기 권한을 확인합니다.
