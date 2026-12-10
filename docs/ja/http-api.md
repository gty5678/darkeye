# DarkEyeはHTTPインターフェースを集める { #darkeye-http }

DarkEye デスクトップアプリは `http://127.0.0.1:56789` でブラウザ拡張機能やローカルツールからのリクエストを受け付けます。情報収集を開始すると、既定で `http://127.0.0.1:56790` の Mosaic Bridgeを呼び出します。

## DarkEyeのインターフェース { #darkeye }

POSTは `Content-Type: application/json`を使用するよう要求し,リクエストボディは最大 1 MiBの JSON オブジェクトである.

| 方法と経路 | 要求 | 反応と行動 |
| --- | --- | --- |
|  `GET /api/v1/health`  | 要求なし | 戻る `{"status":"ok","service":"DarkEye Server"}`弾道窓を拡張するためにデスク端の検知 |
|  `POST /api/v1/check_existence`  |  `items` 番号の文字列の配列. | 戻る `results` オブジェクトは,原始番号文字列でキーを用いて,ブル値がローカルデータベースが収録されているかどうかを表示します。 查询時に先端空白を削除し,大写に変換され,ソフトに削除された記録が未収録処理される. |
|  `POST /api/v1/capture/one`  |  `content` 文字列の空番号を表示する | 終尾の空白を取り出し,収集列に返します `{"status":"success","message":"Data received"}`返信は,リクエストが受信され,クレイプ・アウト・イン・ライブラリーがバックタスクで処理されたことを表示します。 |
|  `POST /api/v1/minnano-actress-capture`  | 拡大送信 `data`、`url` そして `context`・また,直接伝記対象. `context.actress_id` ポジティブは,現在の編集対象と一致する. | 戻る `{"status":"success","message":"Data received"}`・現在の編集対象をマッチする際に女優の編集ページに記入しようとすると,表が提出された後に保存される. |
| `POST /api/v1/crawler-backlog-warning` | `count` プレッシャーラベルの数について`threshold` デフォルトで `13`，`browser` デフォルトで `firefox`。 | デスクトップの警告が浮上すると,戻ってくる `{"status":"success","message":"notified"}`⁇ 値を下回る `{"status":"ignored","reason":"below_threshold"}`。 |
|  `POST /api/v1/cloudflare-challenge-notify`  |  `site` サイト名について`serial` 関連番号は,両方とも空です. | ブラウザで確認を完了し,返事を提示する `{"status":"success","message":"notified"}`。 |

誤った応答は `{"detail":"…"}`.無効な JSON またはリクエストボディは対象でないときに `400` を返します。リクエストボディは過度に `413` を返します。必須フィールドが欠けているときまたはタイプが不一致すると `422` を返します。データベースを重荷する場合は利用できません.または查询が失敗した場合, `500` を返します。登録されていないリクエストは `404` を返します。 `OPTIONS` は `204` を前検出します。

### 要求と応答例 { #_1 }

#### 健康診断 { #_2 }

```http
GET /api/v1/health HTTP/1.1
Host: 127.0.0.1:56789
```

`200 OK` に対応する

```json
{
  "status": "ok",
  "service": "DarkEye Server"
}
```

#### 批量チェック { #_3 }

```http
POST /api/v1/check_existence HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"items":["ABC-123","ABC-456"]}
```

`200 OK` に対応する

```json
{
  "results": {
    "ABC-123": true,
    "ABC-456": false
  }
}
```

#### 単一作品を提出する { #_4 }

```http
POST /api/v1/capture/one HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"content":"ABC-456"}
```

`200 OK` に対応する

```json
{
  "status": "success",
  "message": "Data received"
}
```

`content`を省略したり,空き文字列を入力すると `422 Unprocessable Entity`に戻す

```json
{
  "detail": "content is required"
}
```

#### ミナノの女優情報 { #minnano }

例えば,デスクトップ端が ID を `42` の女優に編集しているとします。

```http
POST /api/v1/minnano-actress-capture HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"context":{"actress_id":42},"url":"https://example.com/actress/123","data":{"日文名":"山田花子","假名":"やまだはなこ","身高":162,"头像地址":"https://example.com/portrait.jpg"}}
```

`200 OK` に対応する

```json
{
  "status": "success",
  "message": "Data received"
}
```

#### クレイプバックアップへの警告 { #_5 }

```http
POST /api/v1/crawler-backlog-warning HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"count":14,"threshold":13,"browser":"chrome"}
```

`200 OK` に対応する

```json
{
  "status": "success",
  "message": "notified"
}
```

`count: 12`を転送すると,`200 OK`に戻ります.

```json
{
  "status": "ignored",
  "reason": "below_threshold"
}
```

#### Cloudflareの確認警告を受け取り { #cloudflare }

```http
POST /api/v1/cloudflare-challenge-notify HTTP/1.1
Host: 127.0.0.1:56789
Content-Type: application/json

{"site":"JavDB","serial":"ABC-456"}
```

`200 OK` に対応する

```json
{
  "status": "success",
  "message": "notified"
}
```

## DarkEyeのクレイブインターフェース { #darkeye_1 }

次の経路は,`http://127.0.0.1:56790`のデフォルトのMosaic Bridgeアドレスを基に設定します。 設定項目はDarkEyeの配置ファイル内の`Crawler`グループに対応します。

| 方法と経路 | 設定項 | 参数と返点 |
| --- | --- | --- |
|  `GET /api/v1/work/{serial_number}`  |  `Crawler/WorkApiBaseUrl`  | DarkEyeは番号を設定されたURLにパス段として追加します。 `ok: true`、`serial_number`作品の対象 `data` ステーションの結果 `per_site`ダークアイは空白を使います `data` 作品を図書館に保管する. |
|  `GET /api/v1/actress/{actress_jp_name}`  |  `Crawler/ActressApiBaseUrl`  | 経路段はURLにコードされた日本語の名前で追加できます `minnano_url` クエリパラメータ. 成功した応答は含まれています `ok: true`、`actress_jp_name` 資料の対象 `data`。 |
|  `GET /api/v1/top-actresses`  |  `Crawler/TopActressesApiUrl`  | 参数なし.成功応答は含有 `ok: true` 日本語名詞組 `names`。 |
| `POST /api/v1/image-dimensions` | `Crawler/CoverFetchApiUrl` のパス末尾に `-dimensions` を追加 | 画像ダウンロード API と同じ `url` を受け取ります。成功時はピクセル単位の寸法のみを `{"success":true,"width":2184,"height":1468}` の形式で返します。 |
|  `POST /api/v1/image`  |  `Crawler/CoverFetchApiUrl`  | JSONのリクエストボディは `{"url":"https://example.com/cover.jpg"}`・成功反応は含有 `success: true` ベース64でコードされている `image`ダークアイは画像をJPEGとして保存します |

作品,女優,熱門リストのインターフェースはHTTP `200`で`ok: false`と`error`に戻る可能性があります. モザイックブリッジが拡張されていない場合,これらの3つのタイプが`503`に戻るよう要求し,結果が超タイムで`504`に戻るよう要求します。有効な画像要求はダウンロード失敗時に`success: false`返却とエラーメッセージです.

寸法取得 API は SSE で `fetch_image_dimensions` を送信します。拡張機能は画像の先頭から最大 256 KiB を読み、`POST /api/v1/image-dimensions-result` に結果を返します。寸法を取得できない場合は `success: false` と `message` を返します。拡張機能が未接続の場合は `503`、タイムアウト時は `504` です。カバーの自動選択では、寸法を取得できない候補を除外します。

### 要求と応答例 { #_6 }

#### 作品を爬行する { #_7 }

応答中の`data`例では,部分作品のフィールドのみを列挙します。

```http
GET /api/v1/work/ABC-456 HTTP/1.1
Host: 127.0.0.1:56790
```

`200 OK` に対応する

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

`503 Service Unavailable` を接続されていない拡張で返します

```json
{
  "detail": "no browser extension connected (SSE)"
}
```

`504 Gateway Timeout`の超時帰還を待っています

```json
{
  "detail": "work merge timed out waiting for browser extension"
}
```

#### 女優のプロフィール { #_8 }

経路の日本語名と查询参数にあるリンクは URL にコード化されます.ここで占拠リンクを使用し,実際の要求が対応する Minnano の詳細ページの URL を伝達します。この参数も省略できます.

```http
GET /api/v1/actress/%E5%B1%B1%E7%94%B0%E8%8A%B1%E5%AD%90?minnano_url=https%3A%2F%2Fexample.com%2Factress%2F123 HTTP/1.1
Host: 127.0.0.1:56790
```

`200 OK` に対応する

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

#### 熱門女優のランキング { #_9 }

```http
GET /api/v1/top-actresses HTTP/1.1
Host: 127.0.0.1:56790
```

`200 OK` に対応する

```json
{
  "ok": true,
  "names": [
    "山田花子",
    "佐藤春香"
  ]
}
```

#### ダウンロード { #_10 }

実際のリクエストはアクセス可能な HTTP または HTTPS 画像リンクを伝達する.

```http
POST /api/v1/image HTTP/1.1
Host: 127.0.0.1:56790
Content-Type: application/json

{"url":"https://example.com/cover.jpg"}
```

`image`の内容が短縮された) `200 OK`

```json
{
  "success": true,
  "image": "/9j/4AAQSkZJRgABAQ..."
}
```

`200 OK`の超時帰還を待っています

```json
{
  "success": false,
  "image": null,
  "message": "未在时限内返回图片"
}
```

## ブラウザのマニュアルでリンクを収集する { #_11 }

1. Chromeまたは Firefox は直接 DarkEye の `56789` ポートに再確認します。ユーザーが作品の"+取得"をクリックすると,送信番号を拡張し,返信が受信されたとき",已提交"を表示します。
2. DarkEyeの`CrawlerScheduler`は,配列から番号を取り出し,作品爬虫接口を呼び出す.デフォルト設定を使用すると,Mosaic Bridgeは`GET /events`のSSE接続を通じて,ブラウザへのミッションを拡張します。
3. 拡張は,爬行結果をMosaic Bridgeに送り返し, DarkEyeが待機中の DarkEyeへの要請を返します。DarkEyeは作品と画像をリポジトリに処理し,再確認後",収録済み"を表示します。

拡張はMinnanoの手動採取,バックアップ提醒およびCloudflare提醒をDarkEyeの`56789`端口に直接送信します。 デフォルト設定を使用すると,作品が提交された後,実際のクレイプは Mosaic Bridgeと接続されたブラウザ拡張を必要とします。
