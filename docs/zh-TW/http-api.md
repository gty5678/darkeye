# DarkEye 採集 HTTP 介面 { #darkeye-http }

DarkEye 桌面程式在 `http://127.0.0.1:56789` 接收瀏覽器擴充功能與本機工具的請求。DarkEye 發起擷取時，預設呼叫 `http://127.0.0.1:56790` 上的 Mosaic Bridge。

## DarkEye 提供的介面 { #darkeye }

POST 請求使用 `Content-Type: application/json`，請求體為 JSON 物件，最大 1 MiB。

| 方法與路徑 | 請求 | 響應與行為 |
| --- | --- | --- |
| `GET /api/v1/health` | 無請求體 | 返回 `{"status":"ok","service":"DarkEye Server"}`，供擴充套件彈窗檢測桌面端。 |
| `POST /api/v1/check_existence` | `items` 為番號字串陣列。 | 返回 `results` 物件，以原始番號字串為鍵，布林值表示本地庫是否已收錄。查詢時去掉首尾空白並轉為大寫，已軟刪除的記錄按未收錄處理。 |
| `POST /api/v1/capture/one` | `content` 為非空番號字串。 | 去掉首尾空白並交給採集佇列，返回 `{"status":"success","message":"Data received"}`。回執表示已收到請求，爬取和入庫由後臺任務處理。 |
| `POST /api/v1/minnano-actress-capture` | 擴充套件傳送 `data`、`url` 和 `context`。也可直接傳資料物件。若 `context.actress_id` 為正數，須與當前編輯物件一致。 | 返回 `{"status":"success","message":"Data received"}`。匹配當前編輯物件時嘗試填入女優編輯頁，表單提交後才儲存。 |
| `POST /api/v1/crawler-backlog-warning` | `count` 為積壓標籤數，`threshold` 預設 `13`，`browser` 預設 `firefox`。 | 達到閾值時彈出桌面提醒，返回 `{"status":"success","message":"notified"}`。低於閾值時返回 `{"status":"ignored","reason":"below_threshold"}`。 |
| `POST /api/v1/cloudflare-challenge-notify` | `site` 為站點名，`serial` 為關聯番號，兩者均可為空。 | 提醒使用者在瀏覽器中完成驗證，返回 `{"status":"success","message":"notified"}`。 |

錯誤響應為 `{"detail":"…"}`。無效 JSON 或請求體不是物件時返回 `400`，請求體過大時返回 `413`，必填欄位缺失或型別不符時返回 `422`，查重資料庫不可用或查詢失敗時返回 `500`。未註冊的請求返回 `404`，`OPTIONS` 預檢返回 `204`。

### 請求與響應示例 { #_1 }

#### 健康檢查 { #_2 }

```http
GET /api/v1/health HTTP/1.1
Host: 127.0.0.1:56789
```

響應 `200 OK`

```json
{
  "status": "ok",
  "service": "DarkEye Server"
}
```

#### 批次查重 { #_3 }

```http
POST /api/v1/check_existence HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"items":["ABC-123","ABC-456"]}
```

響應 `200 OK`

```json
{
  "results": {
    "ABC-123": true,
    "ABC-456": false
  }
}
```

#### 提交單個作品 { #_4 }

```http
POST /api/v1/capture/one HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"content":"ABC-456"}
```

響應 `200 OK`

```json
{
  "status": "success",
  "message": "Data received"
}
```

省略 `content` 或傳入空字串時返回 `422 Unprocessable Entity`

```json
{
  "detail": "content is required"
}
```

#### 接收 Minnano 女優資料 { #minnano }

示例假設桌面端正在編輯 ID 為 `42` 的女優。

```http
POST /api/v1/minnano-actress-capture HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"context":{"actress_id":42},"url":"https://example.com/actress/123","data":{"日文名":"山田花子","假名":"やまだはなこ","身高":162,"头像地址":"https://example.com/portrait.jpg"}}
```

響應 `200 OK`

```json
{
  "status": "success",
  "message": "Data received"
}
```

#### 接收爬蟲積壓提醒 { #_5 }

```http
POST /api/v1/crawler-backlog-warning HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"count":14,"threshold":13,"browser":"chrome"}
```

響應 `200 OK`

```json
{
  "status": "success",
  "message": "notified"
}
```

如果改傳 `count: 12`，則返回 `200 OK`

```json
{
  "status": "ignored",
  "reason": "below_threshold"
}
```

#### 接收 Cloudflare 驗證提醒 { #cloudflare }

```http
POST /api/v1/cloudflare-challenge-notify HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"site":"JavDB","serial":"ABC-456"}
```

響應 `200 OK`

```json
{
  "status": "success",
  "message": "notified"
}
```

## DarkEye 呼叫的爬蟲介面 { #darkeye_1 }

下列路徑以預設的 Mosaic Bridge 地址 `http://127.0.0.1:56790` 為基準。設定項對應 DarkEye 配置檔案中的 `Crawler` 組。

| 方法與路徑 | 設定項 | 引數與返回 |
| --- | --- | --- |
| `GET /api/v1/work/{serial_number}` | `Crawler/WorkApiBaseUrl` | DarkEye 將番號作為路徑段追加到配置的 URL。成功響應包含 `ok: true`、`serial_number`、合併後的作品物件 `data` 和各站結果 `per_site`。DarkEye 使用非空 `data` 處理作品入庫。 |
| `GET /api/v1/actress/{actress_jp_name}` | `Crawler/ActressApiBaseUrl` | 路徑段為 URL 編碼後的日文名，可附加 `minnano_url` 查詢引數。成功響應包含 `ok: true`、`actress_jp_name` 和資料物件 `data`。 |
| `GET /api/v1/top-actresses` | `Crawler/TopActressesApiUrl` | 無引數。成功響應包含 `ok: true` 和日文名陣列 `names`。 |
| `POST /api/v1/image-dimensions` | 在 `Crawler/CoverFetchApiUrl` 的路徑末尾加上 `-dimensions` | 接收與圖片下載介面相同的 `url`。成功時回傳 `{"success":true,"width":2184,"height":1468}`，只包含像素尺寸。 |
| `POST /api/v1/image` | `Crawler/CoverFetchApiUrl` | JSON 請求體為 `{"url":"https://example.com/cover.jpg"}`。成功響應包含 `success: true` 和 Base64 編碼的 `image`，DarkEye 將圖片儲存為 JPEG。 |

作品、女優和熱門榜單介面可能在 HTTP `200` 時返回 `ok: false` 和 `error`。Mosaic Bridge 未連上擴充套件時，這三類請求返回 `503`，等待結果超時時返回 `504`。有效圖片請求在下載失敗時返回 `success: false` 和錯誤訊息。

尺寸介面透過 SSE 傳送 `fetch_image_dimensions`，擴充功能最多讀取圖片開頭的 256 KiB，並透過 `POST /api/v1/image-dimensions-result` 回傳結果。探測失敗時回傳 `success: false` 和 `message`。擴充功能未連線時回傳 `503`，逾時時回傳 `504`。自動選擇封面時會略過無法探測尺寸的候選圖片。

### 請求與響應示例 { #_6 }

#### 爬取作品 { #_7 }

響應中的 `data` 示例只列出部分作品欄位。

```http
GET /api/v1/work/ABC-456 HTTP/1.1
Host: 127.0.0.1:56790
```

響應 `200 OK`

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

擴充套件未連線時返回 `503 Service Unavailable`

```json
{
  "detail": "no browser extension connected (SSE)"
}
```

等待擴充套件回傳超時時返回 `504 Gateway Timeout`

```json
{
  "detail": "work merge timed out waiting for browser extension"
}
```

#### 爬取女優資料 { #_8 }

路徑中的日文名和查詢引數中的連結均做 URL 編碼。此處使用佔位連結，實際請求應傳對應的 Minnano 詳情頁 URL，也可以省略此引數。

```http
GET /api/v1/actress/%E5%B1%B1%E7%94%B0%E8%8A%B1%E5%AD%90?minnano_url=https%3A%2F%2Fexample.com%2Factress%2F123 HTTP/1.1
Host: 127.0.0.1:56790
```

響應 `200 OK`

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

#### 爬取熱門女優榜單 { #_9 }

```http
GET /api/v1/top-actresses HTTP/1.1
Host: 127.0.0.1:56790
```

響應 `200 OK`

```json
{
  "ok": true,
  "names": [
    "山田花子",
    "佐藤春香"
  ]
}
```

#### 下載圖片 { #_10 }

實際請求應傳可訪問的 HTTP 或 HTTPS 圖片連結。

```http
POST /api/v1/image HTTP/1.1
Host: 127.0.0.1:56790
Content-Type: application/json

{"url":"https://example.com/cover.jpg"}
```

響應（`image` 內容已截短） `200 OK`

```json
{
  "success": true,
  "image": "/9j/4AAQSkZJRgABAQ..."
}
```

等待擴充套件回傳超時時返回 `200 OK`

```json
{
  "success": false,
  "image": null,
  "message": "未在时限内返回图片"
}
```

## 瀏覽器手動採集鏈路 { #_11 }

1. Chrome 或 Firefox 擴充套件直接向 DarkEye 的 `56789` 埠查重。使用者點選作品上的「+ 採集」後，擴充套件提交番號，收到回執時顯示「已提交」。
2. DarkEye 的 `CrawlerScheduler` 從佇列取出番號，呼叫作品爬蟲介面。使用預設配置時，Mosaic Bridge 透過 `GET /events` 的 SSE 連線將任務派給瀏覽器擴充套件。
3. 擴充套件把爬取結果回傳給 Mosaic Bridge，由它返回給等待中的 DarkEye 請求。DarkEye 處理作品和圖片入庫，之後查重才會顯示「已收錄」。

擴充套件發出的 Minnano 手動採集、積壓提醒和 Cloudflare 提醒也直接傳送到 DarkEye 的 `56789` 埠。使用預設配置時，作品提交後的實際爬取需要 Mosaic Bridge 和已連線的瀏覽器擴充套件。
