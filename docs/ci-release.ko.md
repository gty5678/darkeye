# GitHub Actions 발매 { #github-actions }

`Native Release`은 Windows x64 및 macOS ARM64에서 구축, 테스트, 패키징을 완료하고 통합적으로 출시되었습니다.

| 상품 | 이 모든 것이 |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
|  `*-setup.exe` / `*-setup.dmg`  | GitHub 발매와 같은 |
| `*-update.tar.zst` | R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

플랫폼은 각각 `windows-x64`와 `macos-arm64`이며, 각각의 목록은 서로를 다루지 않습니다.

## 창고 구성 { #_1 }

GitHub 저장소 Settings → Secrets and variables → Actions에 다음을 추가합니다.

- 비밀 `R2_ENDPOINT_URL`: `https://<ACCOUNT_ID>.r2.cloudflarestorage.com` (R2 콘솔에서 제공되는 S3 API 엔드포인트로 설정)
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- 비밀 `R2_SECRET_ACCESS_KEY`: 대응 비밀 액세스 키.
- Variable `R2_BUCKET`: 목표 버킷 이름

R2 자격증은 목표 버킷을 필요로 하는 객체의 읽기 쓰기 권한을 제공합니다. GitHub는 `GITHUB_TOKEN`를 사용해서 `contents: write`를 선언했습니다.

R2 버킷을 사용자 지정 도메인이나 이미 Worker를 통해 매핑 `https://darkeye.win/`이 객체의 경로를 공개적으로 접근할 수 있도록 유지합니다. `https://darkeye.win/updates/stable/{target}/latest.json`이 목록에서 다운로드 된 주소는 `https://darkeye.win/releases/<文件名>`R2에 업로드하는 것은 도메인이나 워커를 구성하지 않습니다. `latest.json` 가장자리 캐저를 차단하여 오래된 캐저의 지연 업데이트를 피합니다.

## 발동 { #_2 }

- `publish`를 선택하면 외부에 게시됩니다. 선택하지 않은 경우 Actions artefacts만을 생성하고 저장합니다.
- `v*` 태그를 밀어넣기: 자동으로 생성되고 공개되며, 태그는 `CMakeLists.txt`의 버전과 완전히 일치해야 합니다. 예를 들어 `v1.2.5`.
- 만성 게시판은 프로젝트 버전으로 작성된 commit을 가리키는 태그를 사용합니다.

두 플랫폼의 모든 파일, 업데이트 주소와 SHA256을 먼저 검사하고 네 개의 배포 파일을 GitHub 스프레드시트 Release에 업로드합니다. 두 개 업데이트 패키지가 모두 업로드 완료되면 각 플랫폼 목록을 업데이트하고 마지막으로 GitHub Release를 공개합니다. 실패하면 스프레시트가 유지되고 재시험될 수 있습니다. 이미 공개된 동일한 버전의 발매는 커버링을 거부합니다.

로컬 다운로드 된 유물을 확인하세요 (`Darkeye-windows-x64/`와 `Darkeye-macos-arm64/`의 두 개의 서브 카테고리를 유지하십시오):

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

참고로:[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。
