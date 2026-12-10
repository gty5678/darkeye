# DarkEye는 HTTP 인터페이스를 수집합니다. { #darkeye-http }

DarkEye 데스크톱 앱은 `http://127.0.0.1:56789`에서 브라우저 확장 프로그램과 로컬 도구의 요청을 받습니다. DarkEye가 정보 수집을 시작하면 기본적으로 `http://127.0.0.1:56790`의 Mosaic Bridge를 호출합니다.

## DarkEye의 인터페이스 { #darkeye }

POST은 `Content-Type: application/json`를 사용하도록 요청하고, 요구체에는 최대 1 MiB의 JSON 객체가 있습니다.

| 방법과 길 | 요청 | 반응과 행동 |
| --- | --- | --- |
|  `GET /api/v1/health`  | 요청 없이 | 돌아와 `{"status":"ok","service":"DarkEye Server"}`방탄 창을 확장하기 위해 데스크톱 끝을 검사합니다. |
|  `POST /api/v1/check_existence`  |  `items` 숫자 문자열의 집합 | 돌아와 `results` 객체, 원본 번호 문자열로 키우며, 풀값은 로컬베이스가 기록되었는지 표시합니다. 검색 시 첫 번째 빈 공간을 제거하고 대문으로 전환하여 부드럽게 삭제된 기록을 기록되지 않은 상태로 처리합니다. |
|  `POST /api/v1/capture/one`  |  `content` 빈 번호 문자열에 | 마지막 공백을 제거하고 모집열에 넘겨서 반환 `{"status":"success","message":"Data received"}`◆ 재귀는 요청이 수신된 것을 표시하고, 배후 작업으로 처리되고, 스크래핑 및 저장소에 입력됩니다. |
|  `POST /api/v1/minnano-actress-capture`  | 파견을 확대 `data`、`url` 그리고 `context`• 직접적인 정보주체: `context.actress_id` 정수값은 현재 편집 대상과 일치해야 합니다. | 돌아와 `{"status":"success","message":"Data received"}`◆ 현재 편집 대상을 일치시키면서 여배우 편집 페이지를 채우려고 시도하고, 양식을 제출한 후에 저장합니다. |
| `POST /api/v1/crawler-backlog-warning` | `count` 부하표의 수를 위해,`threshold` 기본적으로 `13`，`browser` 기본적으로 `firefox`。 | 마이너스값에 도달하면 데스크탑에서 경고를 튀기고 돌아옵니다 `{"status":"success","message":"notified"}`⁇ 값보다 낮게 돌아온 `{"status":"ignored","reason":"below_threshold"}`。 |
|  `POST /api/v1/cloudflare-challenge-notify`  |  `site` 이 사이트의 이름`serial` 연결 번호를 위해, 둘 다 공허합니다. | 사용자가 브라우저에서 검증을 완료하고 돌아오는 것을 상기시켜줍니다. `{"status":"success","message":"notified"}`。 |

잘못된 응답은 `{"detail":"…"}`이다. 유효하지 않은 JSON 또는 요청체는 객체가 아닌 경우 `400`을 반환하고, 요청체는 너무 오래 된 경우 `413`를 반환하며, 필드 필름이 결여되거나 유형이 일치하지 않을 경우 `422`을 반환하며, 데이터베이스가 사용되지 않거나 문의 실패했을 때 `500`을 반환합니다. 등록되지 않은 요청은 `404`, `OPTIONS`를 미리 확인하여 `204`에 반환합니다.

### 요청 및 응답 예제 { #_1 }

#### 건강검진 { #_2 }

```http
GET /api/v1/health HTTP/1.1
Host: 127.0.0.1:56789
```

`200 OK`에 대한 응답

```json
{
  "status": "ok",
  "service": "DarkEye Server"
}
```

#### 대량 검사 { #_3 }

```http
POST /api/v1/check_existence HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"items":["ABC-123","ABC-456"]}
```

`200 OK`에 대한 응답

```json
{
  "results": {
    "ABC-123": true,
    "ABC-456": false
  }
}
```

#### 개별 작품 { #_4 }

```http
POST /api/v1/capture/one HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"content":"ABC-456"}
```

`200 OK`에 대한 응답

```json
{
  "status": "success",
  "message": "Data received"
}
```

`content`를 생략하거나 빈 문자열을 입력할 때 `422 Unprocessable Entity`를 반환

```json
{
  "detail": "content is required"
}
```

#### 미나노 여인정보 { #minnano }

예를 들어, 데스크톱 끝에서 ID를 `42`로 편집하고 있는 여배우를 가정하자.

```http
POST /api/v1/minnano-actress-capture HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"context":{"actress_id":42},"url":"https://example.com/actress/123","data":{"日文名":"山田花子","假名":"やまだはなこ","身高":162,"头像地址":"https://example.com/portrait.jpg"}}
```

`200 OK`에 대한 응답

```json
{
  "status": "success",
  "message": "Data received"
}
```

#### 크래퍼 백업 경고 { #_5 }

```http
POST /api/v1/crawler-backlog-warning HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"count":14,"threshold":13,"browser":"chrome"}
```

`200 OK`에 대한 응답

```json
{
  "status": "success",
  "message": "notified"
}
```

`count: 12`를 전송하면 `200 OK`로 돌아옵니다.

```json
{
  "status": "ignored",
  "reason": "below_threshold"
}
```

#### 클라우드 플레어 확인 경고를 수신 { #cloudflare }

```http
POST /api/v1/cloudflare-challenge-notify HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"site":"JavDB","serial":"ABC-456"}
```

`200 OK`에 대한 응답

```json
{
  "status": "success",
  "message": "notified"
}
```

## DARKEY의 설치류 인터페이스 { #darkeye_1 }

다음 경로는 기본적으로 Mosaic Bridge의 `http://127.0.0.1:56790` 주소를 기준으로 한다. 설정 항목은 DarkEye 프로파일에서 `Crawler` 그룹에 해당한다.

| 방법과 길 | 설정 항목 | 매개 변수와 반환 |
| --- | --- | --- |
|  `GET /api/v1/work/{serial_number}`  |  `Crawler/WorkApiBaseUrl`  | DarkEye는 번호를 구성된 URL에 경로로 추가합니다. `ok: true`、`serial_number`융합된 작품의 대상 `data` 그리고 각 스테이션의 결과 `per_site`DarkEye: 비공개 `data` 도서관에서 작품을 처리하는 |
|  `GET /api/v1/actress/{actress_jp_name}`  |  `Crawler/ActressApiBaseUrl`  | 로드파트는 URL에 암호화된 일본어 이름을 추가할 수 있습니다. `minnano_url` 질의 매개 변수: 성공한 응답은 포함됩니다 `ok: true`、`actress_jp_name` 정보주체 `data`。 |
|  `GET /api/v1/top-actresses`  |  `Crawler/TopActressesApiUrl`  | 매개 변수 없습니다. 성공적인 응답은 포함됩니다. `ok: true` 일본어 이름 집합 `names`。 |
| `POST /api/v1/image-dimensions` | `Crawler/CoverFetchApiUrl`의 경로 끝에 `-dimensions` 추가 | 이미지 다운로드 API와 같은 `url`을 받습니다. 성공하면 픽셀 크기만 `{"success":true,"width":2184,"height":1468}` 형식으로 반환합니다. |
|  `POST /api/v1/image`  |  `Crawler/CoverFetchApiUrl`  | JSON 요청은 `{"url":"https://example.com/cover.jpg"}`성공한 응답은 포함됩니다. `success: true` 그리고 Base64로 `image`DARKEY는 JPEG로 사진을 저장합니다. |

작품, 여배우 및 핫리스트 인터페이스는 HTTP `200`에서 `ok: false`와 `error`을 반환할 수 있습니다. 모자이크 브리지가 확장되지 않은 경우, 이 세 가지 유형은 `503`를 반환하고 결과물을 초시간으로 기다리는 동안 `504`을 반환합니다. 유효한 이미지 요청은 다운로드 실패로 `success: false`과 오류 메시지를 반환합니다.

크기 확인 API는 SSE로 `fetch_image_dimensions`를 보냅니다. 확장 프로그램은 이미지 앞부분에서 최대 256 KiB를 읽고 `POST /api/v1/image-dimensions-result`로 결과를 반환합니다. 크기를 확인하지 못하면 `success: false`와 `message`를 반환합니다. 확장 프로그램이 연결되지 않으면 `503`, 응답 시간이 초과되면 `504`를 반환합니다. 표지 자동 선택에서는 크기를 확인할 수 없는 후보를 건너뜁니다.

### 요청 및 응답 예제 { #_6 }

#### 작품들을 찾아내기 { #_7 }

응답의 `data` 예제에서는 일부 작품 필드를만 나열합니다.

```http
GET /api/v1/work/ABC-456 HTTP/1.1
Host: 127.0.0.1:56790
```

`200 OK`에 대한 응답

```json
{
  "ok": true,
  "serial_number": "ABC-456",
  "data": {
    "serial_number": "ABC-456",
    "jp_title": "作品タイトル",
    "release_date": "2025-04-15",
    "cover_url_list": [
      "https://example.com/cover.jpg"
    ]
  },
  "per_site": {}
}
```

연결되지 않은 경우 확장 `503 Service Unavailable`를 반환합니다

```json
{
  "detail": "no browser extension connected (SSE)"
}
```

`504 Gateway Timeout`으로 돌아오는 시간

```json
{
  "detail": "work merge timed out waiting for browser extension"
}
```

#### 여성분야 { #_8 }

도로의 일본어 이름과 쿼리 매개 변수의 링크는 모두 URL를 코딩합니다. 여기서 위치 링크를 사용하여 실제 요청이 해당 미나노 세부 페이지 URL를 전달해야 하며, 이 매개 변수를 생략할 수도 있습니다.

```http
GET /api/v1/actress/%E5%B1%B1%E7%94%B0%E8%8A%B1%E5%AD%90?minnano_url=https%3A%2F%2Fexample.com%2Factress%2F123 HTTP/1.1
Host: 127.0.0.1:56790
```

`200 OK`에 대한 응답

```json
{
  "ok": true,
  "actress_jp_name": "山田花子",
  "data": {
    "日文名": "山田花子",
    "假名": "やまだはなこ",
    "身高": 162,
    "头像地址": "https://example.com/portrait.jpg"
  }
}
```

#### 인기 여배우 목록에 올라 { #_9 }

```http
GET /api/v1/top-actresses HTTP/1.1
Host: 127.0.0.1:56790
```

`200 OK`에 대한 응답

```json
{
  "ok": true,
  "names": [
    "山田花子",
    "佐藤春香"
  ]
}
```

#### 사진을 다운로드 { #_10 }

실제 요청은 액세스 가능한 HTTP 또는 HTTPS 이미지 링크를 전송해야 합니다.

```http
POST /api/v1/image HTTP/1.1
Host: 127.0.0.1:56790
Content-Type: application/json

{"url":"https://example.com/cover.jpg"}
```

"그건 정말 좋은 일이야!"`image` [중고] `200 OK`

```json
{
  "success": true,
  "image": "/9j/4AAQSkZJRgABAQ..."
}
```

`200 OK`으로 돌아오는 시간

```json
{
  "success": false,
  "image": null,
  "message": "未在时限内返回图片"
}
```

## 브라우저에서 링크를 수동으로 수집 { #_11 }

1. Chrome 또는 Firefox은 DarkEye의 `56789` 포트로 직접 검색을 확장합니다. 사용자가 작업에 대한 "+ 수집"을 클릭하면 제출 번호를 확장하여 회귀를 받으면 "가신 것"을 표시합니다.
2. DarkEye의 `CrawlerScheduler`는 순서열에서 번호를 뽑아 작품爬虫 인터페이스를 호출합니다. 기본 설정을 사용했을 때, Mosaic Bridge는 `GET /events`의 SSE 연결을 통해 브라우저에 임무를 확장합니다.
3. 확장된 크래프 결과를 Mosaic Bridge로 전송하여 대기 중인 DarkEye에 반환하도록 요청합니다. DarkEye는 작업과 사진을 저장소에 처리하고 다시 확인하면 "가장 된 것"을 표시합니다.

확장으로 Minnano의 수동 추수, 부하 경고 및 Cloudflare 상기도 직접 DarkEye의 `56789` 항구로 전송된다. 기본 설정을 사용하면 작업이 제출된 후 실제 스크래핑은 Mosaic Bridge와 연결된 브라우저 확장자를 필요로 한다.
