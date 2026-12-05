# DarkEyeのデータベース Schema { #darkeye-schema }

スqliteは,主にゼロ配置で採用されています.

設計されたERD画像はExcalidrawで,データベース全体のアーキテクチャがそうであり,非常に完ぺきです.


SQLite で保存され,UTF8 で処理されます.
Excel から外出するときに utf8 を指す
SQLite は utf8 を設定する
日本語に関する問題です



状態分類
- 運動 (身体・心)
- 身体は正常ですが,セックスも可能です.
- 抵抗 (肉体的にも強く抵抗)
- 精神的な放纵が,肉体的にセックス,反神感,喜びと放纵を表現し,恥や抵抗もなく,前置条件は消極的である.
- 恥 (心理的抵抗 + 快感は道徳的な負担や社会的不安を混ぜ,身体を遮る行動, ⁇ 腿,縮小,強制される,顔が赤い,前置条件が消極的である)
- 嫌がらせの快感 (強度が高い,嫌がらせは強いけどセックスしたい,前置条件は消極的)
- 無表情 (無表情,前置条件は消極)



> `resources/sql/initTABLE.sql` (公共図書館) と `resources/sql/initPrivateTable.sql` (私立図書館) を基に整理しています.

---

## 1 概要 { #_1 }

| データベース | 文書 | 目的 |
|--------|------|------|
|  **public.db**  | initTABLE.sql | 作品,女優,男優,レーベル,プロデューサーなど |
| **private.db** | initPrivateTable.sql | 人々の行動データ収集, ⁇ 管,セックス,朝食など |

** 注意 **: `tag` 表は `tag_type`に依存し, `prefix_maker_relation` は `maker`に依存する. `tag_type`と `maker`は種子データや移行脚本で作成される可能性があります.

---

## 2 公共図書館 (public.db) { #publicdb }

### 2.1 作品表 { #21-work }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| work_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| serial_number | TEXT | NOT NULL, UNIQUE | 番号 |
| director | TEXT |  | 監督 |
| story | TEXT |  | パーソナル・シーン |
| release_date | TEXT |  | 公開時間 |
| image_url | TEXT |  | カバー画像写真の経路 |
| video_url | TEXT |  | 動画の経路 |
| cn_title | TEXT |  | 中国語タイトル |
| jp_title | TEXT |  | 日本語タイトル |
| cn_story | TEXT |  | 中国語劇場 |
| jp_story | TEXT |  | 日本語劇 |
| create_time | TEXT | DEFAULT now | 作成時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |
| is_deleted | INTEGER | DEFAULT 0 | ソフト削除マーク |
| javtxt_id | INTEGER |  | JavTxt関連ID |

**Trigger**: `update_work_timestamp` 更新時に自動更新 `update_time`

---

### 2.2 女優  ⁇  女優表 { #22-actress }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| actress_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| birthday | TEXT |  | 誕生日 |
| height | INTEGER |  | 高さ (cm) |
| bust | INTEGER |  | 胸の周りを |
| waist | INTEGER |  | 腰を囲む |
| hip | INTEGER |  | 周りを囲む |
| cup | TEXT |  | 帽子 |
| debut_date | TEXT |  | 出発日期 |
| need_update | INTEGER | DEFAULT 1 | 1=クレイブ更新,0=不要 |
| create_time | TEXT | DEFAULT now | 作成時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |
| image_urlA | TEXT |  | 顔はA |
| image_urlB | TEXT |  | 顔はB |
| minnano_url | TEXT |  | ミナノのリンク |

**Trigger**: `update_actress_timestamp` 更新時に自動更新 `update_time`

---

### 2.3 actress_name  ⁇  女優の名前リスト { #23-actress_name }

複数名と名前変更の連鎖をサポートする.

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| actress_name_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| actress_id | INTEGER | FK → actress | 女人ID |
| name_type | INTEGER |  | 1=主名,0=非主名 |
| cn | TEXT |  | 中国語名 |
| jp | TEXT |  | 日本語名 |
| en | TEXT |  | 英語名 |
| kana | TEXT |  | 偽名 |
| redirect_actress_name_id | INTEGER | FK → actress_name | 名前変更チェーン,NULLが最新名を表示する |

---

### 2.4 work_actress_relation  ⁇ 作品 - 女優関係表 { #24-work_actress_relation- }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| work_actress_relation_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| work_id | INTEGER | FK → work, NOT NULL | 作品ID |
| actress_id | INTEGER | FK → actress, NOT NULL | 女人ID |
| job | TEXT |  | 職務や上司など |
| age | TEXT |  | 年齢 (若者) |
| married | TEXT |  | 恋愛相手の妻や女友など |
| state | TEXT |  | アクティブとして) |

---

### 2.5 メーカー  ⁇  メーカーの表 { #25-manufacturer }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| manufacturer_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| cn_name | TEXT |  | 中国語名 |
| jp_name | TEXT |  | 日本語名 |
| aliases | TEXT |  | 他の名前 |
| detail | TEXT |  | 他の情報 |
| logo_url | TEXT |  | ロゴの経路 |

> 注: 移行脚本では `maker` 表に移動し, `prefix_maker_relation` は `maker` を参照します。

---

### 2.6 label  ⁇ 工場牌表 { #26-label }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| label_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| jp_name | TEXT |  | 日本語名 |
| detail | TEXT |  | 他の情報 |

---

### 2.7 タグ  ⁇  タグ表 { #27-tag }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| tag_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| tag_name | TEXT | NOT NULL, UNIQUE | タグ名 |
| tag_type_id | INTEGER | FK → tag_type | タグタイプID |
| color | TEXT | DEFAULT '#cccccc' | 緑色の色 (x) |
| redirect_tag_id | INTEGER | FK → tag | ターゲットをリダイレクトする tag_id |
| detail | TEXT |  | 解説 |

---

### 2.8 work_tag_relation 作品-タグ関係表 { #28-work_tag_relation- }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| work_tag_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| work_id | INTEGER | FK → work | 作品ID |
| tag_id | INTEGER | FK → tag | タグ ID |

**UNIQUE**(work_id, tag_id) 関連を繰り返さないようにする

---

### 2.9 俳優  ⁇  男優表 { #29-actor }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| actor_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| birthday | TEXT |  | 誕生年 |
| height | INTEGER |  | 高さ |
| handsome | INTEGER |  | 値 0/1/2 |
| fat | INTEGER |  | 肥満で痩せた 0/1/2 |
| need_update | INTEGER | DEFAULT 1 | 更新が必要かどうか |
| create_time | TEXT | DEFAULT now | 作成時間 |

---

### 2.10 actor_name  ⁇  男子の名前リスト { #210-actor_name }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| actor_name_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| actor_id | INTEGER | FK → actor | 男子のID |
| name_type | INTEGER |  | 1=主名,0=非主名 |
| cn | TEXT |  | 中国語名 |
| jp | TEXT |  | 日本語名 |
| en | TEXT |  | 英語名 |
| kana | TEXT |  | 偽名 |

---

### 2.11 work_actor_relation  ⁇ 作品 - 男子の関係表 { #211-work_actor_relation- }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| work_actor_relation_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| work_id | INTEGER | FK → work, NOT NULL | 作品ID |
| actor_id | INTEGER | FK → actor, NOT NULL | 男子のID |

---

### 2.12 prefix_maker_relation  ⁇ 番号前 ⁇ -商人関係表 { #212-prefix_maker_relation- }

製作者へのマッピングを番号前線でします

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| prefix_maker_relation_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| prefix | TEXT |  | SSISのような番号の前列 |
| maker_id | INTEGER | FK → maker | 商人ID |

---

## 3 プライベート・ライブラリー (private.db) { #privatedb }

### 3.1 db_version データベースのバージョン表 { #31-db_version }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| version | TEXT | NOT NULL | バージョン番号 |
| applied_at | DATETIME | DEFAULT now | 適用時間 |
| description | TEXT |  | 解説 |

---

### 3.2 favorite_actress カテゴリー:女優のコレクション { #32-favorite_actress }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| favorite_actress_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| actress_id | INTEGER | UNIQUE, NOT NULL | 公開図書館 actress_id |
| jp_name | TEXT | NOT NULL | 日本語名前のバックアップ |
| added_time | TEXT | NOT NULL, DEFAULT now | 収集時間 |

---

### 3.3 favorite_work カテゴリー:作品集 { #33-favorite_work }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| favorite_work_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| work_id | INTEGER | UNIQUE, NOT NULL | パブリック・ライブラリ work_id |
| serial_number | TEXT | UNIQUE, NOT NULL | 番号のバックアップ |
| added_time | TEXT | NOT NULL, DEFAULT now | 収集時間 |

---

### 恋愛記録表 { #34-love_making }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| love_making_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| event_time | TEXT |  | 時間 (正確には時間) |
| rating | INTEGER | NOT NULL, CHECK(1-5) | 満足度 1 5 |
| comment | TEXT |  | 評価 |
| create_time | TEXT | DEFAULT now | 作成時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |

**Trigger**: `update_love_making_timestamp` 更新時に自動更新 `update_time`

---

### 3.5 masturbation  ⁇ 管記録表 { #35-masturbation }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| masturbation_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| work_id | INTEGER |  | 関連作品 ID |
| serial_number | TEXT |  | 番号は冗談 |
| start_time | TEXT |  | 飛行時間 (精度:分) |
| tool_name | TEXT |  | 道具 (手/飛行機杯など) |
| rating | INTEGER | NOT NULL, CHECK(1-5) | 満足度 1 5 |
| comment | TEXT |  | コメント |
| create_time | TEXT | DEFAULT now | 作成時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |

---

### 3.6 性的_arousal 朝の勃起記録表 { #36-sexual_arousal }

| リスト名 | タイプ | 制限 | 解説 |
|------|------|------|------|
| sexual_arousal_id | INTEGER | PK, AUTOINCREMENT | 主要鍵 |
| arousal_time | TEXT |  | 午前中の時間 (精度が1時間) |
| comment | TEXT |  | 海外の反応 |
| create_time | TEXT | DEFAULT now | 作成時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |

**Trigger**: `update_sexual_arousal_timestamp` 更新時に自動更新 `update_time`

---

## 4 依存表 ((上記の init スクリプトで定義されていない) { #init }

次の表は引用されているが,`initTABLE.sql`/`initPrivateTable.sql`で定義されていない.

### タグ_type  ⁇  タグタイプ表 { #tag_type }

| リスト名 | タイプ | 解説 |
|------|------|------|
| tag_type_id | INTEGER | 主要鍵 |
| tag_type_name | TEXT | 簡潔な中国語主名 |
| name_ja | TEXT | 日本語名 |
| name_zh_tw | TEXT | 繁体中語の名前 |
| name_ko | TEXT | 韓国語名 |
| tag_order | INTEGER | 排列 |

### maker  ⁇  メーカー表 (製造者からの移行) { #maker-manufacturer }

| リスト名 | タイプ | 解説 |
|------|------|------|
| maker_id | INTEGER | 主要鍵 |
| jp_name | TEXT | 日本語名 |
| aliases | TEXT | 他の名前 |
| detail | TEXT | 解説 |
| logo_url | TEXT | ロゴの経路 |

---

## 5 物理的な関係図 { #_2 }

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

## 6 図書間の查询説明 { #_3 }

民間図書館が承認 `ATTACH DATABASE` 固定リンク `priv`公共図書館は主蔵庫である.

```sql
-- 跨库：撸管记录关联作品
SELECT m.*, w.serial_number
FROM priv.masturbation m
LEFT JOIN work w ON m.work_id = w.work_id;
```
