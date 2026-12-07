
## アプリのダウンロード { #_1 }

![アプリのダウンロード](assets/下载软件.JPG)

ページ下部にあるブラウザ拡張機能もダウンロードします。

## ブリッジとブラウザ拡張機能のインストール { #_2 }

### ブリッジの起動 { #_3 }

![](assets/mosic.jpg)

ダウンロードしたブリッジを指定し、自動起動をオンにします。

ここでは、解凍済みの拡張機能をローカルで読み込む手順を説明します。ストアのアカウントは不要です。3 種類のブラウザすべてにインストールできます。ページが重複して開かないよう、自動収集は 1 種類のブラウザだけで有効にしてください。

### Firefox 拡張機能 { #firefox }

1. Firefox を開き、アドレスバーに `about:debugging#/runtime/this-firefox` と入力します。
2. **一時的なアドオンを読み込む**（Load Temporary Add-on）をクリックします。
3. ファイル選択ダイアログで、リポジトリ内の `extensions/firefox_capture/manifest.json` を選んで開きます。
4. 右上に `DarkEye Capture` のアイコンが表示されれば読み込み完了です。
   - アイコンが表示されていることを確認します。
   - ブラウザを終了または再起動した後は、拡張機能を再度読み込んでください。

![](assets/firefox.JPG)
![](assets/choosefile_firefox.JPG)

### Chrome 拡張機能 { #chrome }

1. Chrome を開き、アドレスバーに `chrome://extensions/` と入力します。
2. 右上にある **デベロッパー モード** をオンにします。
3. **パッケージ化されていない拡張機能を読み込む**（Load unpacked）をクリックします。
4. ダイアログで `extensions/chrome_capture` フォルダーを選びます。
5. 拡張機能の一覧で、次の項目を確認します。
   - `DarkEye Capture` が表示され、有効になっています。
   - **詳細**を開いて実行状態を確認します。
     - バックグラウンドページの種類は *Service Worker* です。
     - アプリから自動収集の指示を受け取るための Offscreen ドキュメントが実行されています。

![](assets/chrome.JPG)
![](assets/choosefile.JPG)

### Edge 拡張機能 { #edge }

Edge は Chromium ベースなので、`extensions/chrome_capture` フォルダーをそのまま使えます。

1. Edge を開き、アドレスバーに `edge://extensions/` と入力します。
2. 左下にある **開発者モード**（Developer mode）をオンにします。
3. **展開して読み込み**（Load unpacked）をクリックします。
4. ダイアログで `extensions/chrome_capture` フォルダーを選びます。
5. 拡張機能の一覧で `DarkEye Capture` が有効になっていることを確認します。

> 自動収集に使うブラウザを 1 つ選んでください。
> - Firefox を使う場合は、Chrome と Edge 側の `DarkEye Capture` を無効にします。
> - Chrome または Edge を使う場合は、Firefox のアドオン管理から `DarkEye Capture` を無効にします。

![](assets/edge.JPG)
![](assets/choosefile.JPG)

## 新しい作品情報を追加する { #_4 }

主な方法は 3 つあります。最初はブラウザ拡張機能を使う方法がおすすめです。

### 方法 1：ブラウザ拡張機能から取り込む（推奨） { #_5 }

普段 javdb、javlibrary、javtxt などで作品を探す場合に適しています。

DarkEye を起動し、前の節に沿って Firefox 拡張機能を読み込みます。Firefox で対応サイトのいずれかを開きます。以下は javdb の例です。

![](assets/javdb.JPG)

登録したい作品の詳細ページを開きます。

![](assets/javdb_detail.JPG)

拡張機能とアプリが動作していれば、作品ページにコレクション追加ボタンが表示されます。クリックするとメタデータの取得が始まり、ローカルデータベースに保存されます。

取得中はブラウザで javlibrary が開きます。Cloudflare の確認画面が表示された場合は、画面に従って手動で確認を完了します。取得項目には公開日、監督、中国語と日本語のタイトル、あらすじ、出演者、タグ、カバーなどがあります。

### 方法 2：ローカル動画を品番から識別する { #_6 }

すでに動画ファイルを持っていて、品番を自動で特定して登録したい場合に適しています。

1. DarkEye で **設定 → 動画** を開きます。
2. 動画を保存しているフォルダーを追加します。複数のフォルダーを指定できます。
3. パス一覧の下にある、ローカル動画をスキャンして品番を抽出・登録するボタンをクリックします。

![](assets/扫描视频.jpg)

指定したフォルダーをスキャンし、ファイル名から品番を抽出します。識別した品番は取得キューに追加され、オンラインの情報で補完されます。リクエストは約 20 秒に 1 回送信されます。

連続して多数の作品を取得すると、サイト側のアクセス制限に達することがあります。大量のファイルを処理するときは、何回かに分けてください。

自動識別の結果を確認するには、作品一覧で品番を右クリックし、編集画面で必要な項目を修正してください。

### 方法 3：品番を手動で登録する { #_7 }

品番を控えておきたい場合や、特定の作品を追加したい場合に使います。アプリ内で W キーを押すと、「作品の追加と情報の補完」ウィンドウが開きます。

![](assets/add_work.JPG)

品番を大文字で入力して追加すると、スクレイパーが情報を自動で補完します。

### mdcz nfo ファイルを輸入する { #mdcz-nfo }

![](assets/mdcznfo导入.jpg)
設定されたこのインターフェースでは,ビデオアドレスを追加し,スキャンインポートを実行できます.


### Jedio NFO ファイルを輸入する { #jedio-nfo }

標準NFOファイル形式参照 https://kodi.wiki/view/NFO_files/Templates 中の映画

この例は,nfoの形式を次のように示します
```
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<movie>
  <source>https://javdb.com/v/zkAxQ</source>
  <plot>
  </plot>
  <title>神回！神回！！神回！！！…ハリウッドか！って位の世界観！！！雨のネオン街を颯爽と歩く謎のフルフェイス全身ラバー美女！！！…ブレードランナーか！！！これが激レアなんです！！！そしてこんな格好で外歩く様な女はアッチ(セックス)の方もスゲーに決まってるんです！！！年初めにこんな〝どエロい〟女見たらもぉ普通のAV見れなくなっちゃうから気をつけて！！！マジ半端ないエロさです！！！：夜の巷を徘徊する〝激レア素人〟！！ 11</title>
  <director>
  </director>
  <rating>0</rating>
  <criticrating>
  </criticrating>
  <year>2019</year>
  <mpaa>
  </mpaa>
  <customrating>
  </customrating>
  <countrycode>
  </countrycode>
  <premiered>2019-01-03</premiered>
  <release>2019-01-03</release>
  <runtime>94</runtime>
  <country>
  </country>
  <studio>プレステージプレミアム(PRESTIGE PREMIUM)</studio>
  <id>MIUM-359</id>
  <num>MIUM-359</num>
  <genre>HDTV</genre>
  <genre>苗條</genre>
  <genre>蕩婦</genre>
  <genre>巨乳</genre>
  <genre>美臀</genre>
  <genre>女優按摩棒</genre>
  <tag>夜の巷を徘徊する激レア素人</tag>
  <thumb>C:\Users\yin\Desktop\BigPic\MIUM-359.jpg</thumb>
  <thumb>E:\Jvedio-5.3.1\data\Daxoel\pic\SmallPic\MIUM-359.jpg</thumb>
  <fanart>
    <thumb preview="https://c0.jdbstatic.com/samples/zk/zkAxQ_l_0.jpg">https://c0.jdbstatic.com/samples/zk/zkAxQ_l_0.jpg</thumb>
    <thumb preview="https://c0.jdbstatic.com/samples/zk/zkAxQ_l_1.jpg">https://c0.jdbstatic.com/samples/zk/zkAxQ_l_1.jpg</thumb>
    <thumb preview="https://c0.jdbstatic.com/samples/zk/zkAxQ_l_2.jpg">https://c0.jdbstatic.com/samples/zk/zkAxQ_l_2.jpg</thumb>
    <thumb preview="https://c0.jdbstatic.com/samples/zk/zkAxQ_l_3.jpg">https://c0.jdbstatic.com/samples/zk/zkAxQ_l_3.jpg</thumb>
  </fanart>
  <actor>
    <name>二宮和香</name>
    <thumb>https://www.javsee.in/pics/actress/p37_a.jpg</thumb>
  </actor>
  <actor>
    <name>森林原人</name>
    <thumb>https://c0.jdbstatic.com/avatars/pp/PpQ0.jpg</thumb>
  </actor>
</movie>
```

海外のメディアは,

設定:> 単一のNFOデータを輸入する



### Jvedioからデータを転送 { #jvedio }
ありがとうございました[4965898](https://github.com/4965898)Jvedioのデータを nfo で輸出し,そのソフトウェアにインポートできる脚本を書いた

https://raw.githubusercontent.com/de4321/darkeye/refs/heads/main/scripts/jvideo2nfo.py

ブラウザを開くと右鍵で保存pyファイル

また,Scripts/jvideo2fno.pyでリポジトリの位置を公開し,ダウンロードできます.

下の2つの位置を修正する
![](assets/jvedio2nfo.jpg)

Pythonで脚本を実行して,nfoを含む嗅覚フォルダを作成する

ソフトウェアを4つの方法で輸入します。


## 作品の情報は不完全ですか? { #_8 }
例えば,カバー画像なし,タイトルなし,またfc2のようなタグもありません.スクレイパーのウェブサイトには対応する情報がないので.
![](assets/作品信息不完整.JPG)

下の4つのリンクをクリックして,この作品のないスクレイパーを代表する情報源がない場合,問題がある場合,またはネットワーク上の問題がある場合は,左側のスクレイパー区でデータを補充できます.
![](assets/外部链接区.JPG)

## 速やかに欠けている情報を補うにはどうすればいいのか? { #_9 }

サイトに欠けている情報は,ターゲットサイトの情報ですが,ネットワーク上の問題が得られないので,補充することができます.

Wを押して,下にあるインターフェースが表示されます.
![](assets/补充缺失信息.jpg)

右側で補充する情報を選択し,漏洞をクリックすると,左側の情報のないFC2などを除外することをお勧めします。

フィルムAは時間のみが欠け,ビデオBは片商のみが欠け,この時点で時間と片商を選択した場合,AとBをクレイブに追加し,最後にAの時間とBの片商のみが更新され,他の原作は覆われません.

オリジナルをカバーするには,作品編集ページをクリックしてこのスクレイパーを通り抜けるだけで,カバーが確認されます.


## 作品の情報をどのように変更するか { #_10 }

![](assets/作品页.jpg)
- クリック番号をコピーできます

- 左クリックすると,ジャンプ作品の詳細ページです

- 右クリックすると,作品を跳ね返します。

![](assets/作品修改页.jpg)
1. カバー画像タッチは,地元の画像を探す点击またはjavlibの画像を直接引くことができます.右鍵で,地元の画像の位置を開きます.

2. 外部ナビゲーションは様々なサイトへ移動できます

3. スクレイパーが選択され,クレープ後ページを更新し,更新後にタグボックスを提示し,変更を提出できます

4. 女性の選択器

5. 男子の選択器

6. 基本情報

7. 詳細ページへ移動する

8. ボタンを提出する

9. 標識選出器,左 ⁇ は標識

10. 関連図,ジャンプをクリックする

11. 編集区は,感受を書き込み,映像を撮影し, `[[ ]]`で他の作品にリンクし,力方向グラフで表示できます.

編集は自由で修正できる,主にスクレイパー地帯

![](assets/爬虫区.JPG)
このスクレイパー区は,インターネット上の情報が存在している場合に限れば,適切な情報を選択し,ダウンロードをクリックします。更新後にはオレンジ色の提示が表示されます.


## 女性のメッセージの変更は? { #_11 }
灰色のボタンをたくさん見ると,慌てずに Ctrl/Cmd+Pを押して"更新標識が更新される女優情報"を選択します。スクレイパーは自動的に処理されますが,スクレイパーは万能ではありません.
![](assets/女优区.jpg)

右鍵で作品編集区に入ります
![](assets/更新女优2.jpg)

下の女優選区では,奇妙なものを全部取り出して保存します。
![](assets/更新女优3.jpg)

そして,この奇妙な女優の区画に戻り,右鍵で編集を入力してください
![](assets/更新女优4.jpg)

削除ボタンをクリックして女優を削除
![](assets/更新女优5.jpg)

## 女生はグレーですか? { #_12 }
検索結果が多くなったり,誤ったスクレイパーだったり,
![](assets/爬虫后灰色女优.jpg)

クリックしてジャンプ
![](assets/手动选择女优1.jpg)

選択する女性をクリック
![](assets/手动选择女优2.jpg)

プラグインを設置した場合は,右下端に収集ボタンをクリックします。
![](assets/手动选择女优3.jpg)

収集後情報はパネルに更新され,送信をクリックすると右側の中国語はゆっくり編集する必要があります.上には優先表示があります.
![](assets/手动选择女优4.jpg)



## 男は灰? { #_13 }
メディアは,この情報を手動で収集するしか方法はない.



## パーソナライズされた外部リンク { #_14 }
リンクはJsonによって動いています

![](assets/自定义编辑外链1.JPG)


`data/crawler_nav_buttons.json`の jsonファイルを開く
![](assets/自定义编辑外链2.JPG)

名前を含む単一の例,ジャンプする url と説明, {serial} の特殊符号を含めて,この符号を持つ場合,現在のページから入力された番号を削除します。
```
  {
    "name": "javtxt",
    "url": "https://javtxt.com/search?type=id&q={serial}",
    "description": "获得故事与标题，但是没有封面"
  },
```

次の例では, fanza の検索 ID をのみ受け入れるサイトがある.例えばipx00247 による質問で `"serial_transform": "fanza",` を追加します。
```
  {
    "name": "fanza",
    "url": "https://www.dmm.co.jp/search/=/searchstr={serial}/limit=30/sort=rankprofile",
    "serial_transform": "fanza",
    "description": "fanza售卖网站，非日本本土，需日本vpn且特殊插件才能访问"
  },
```

この例を加えることで,より良い地形を配置できるよう強くお勧めします。
```
  {
    "name": "fanza大图封面",
    "url": "https://awsimgsrc.dmm.co.jp/pics_dig/digital/video/{serial}/{serial}pl.jpg",
    "serial_transform": "fanza",
    "description": "fanza大图封面可能链接"
  },
```


## LLM を使った翻訳 { #llm }

LLM 翻訳を有効にすると、取得元の中国語タイトルやあらすじに代わり、日本語のタイトルとあらすじから中国語訳を生成します。失敗した項目は空欄になり、後から補完できます。

### 外部 API を使う { #api }

OpenAI 互換の翻訳 API を設定できます。

### ローカルで実行する（推奨） { #_15 }

以下では、VRAM 8 GB の RTX 5060 を例にします。llama.cpp や Ollama が使えます。GPU を使う場合は環境に合う CUDA 版か Vulkan 版を選択します。GPU がない場合は CPU 版を使います。

- [llama.cpp のリリース](https://github.com/ggml-org/llama.cpp/releases)
- [Sakura 7B GGUF](https://huggingface.co/SakuraLLM/Sakura-7B-Qwen2.5-v1.0-GGUF/tree/main)
- [Sakura 14B GGUF](https://huggingface.co/SakuraLLM/Sakura-14B-Qwen3-v1.5-GGUF)

Q4 量子化など、使用するハードウェアで実行できる GGUF モデルをダウンロードします。

#### llama.cpp { #llamacpp }

DarkEye で **設定 → 外部翻訳サービス** を開き、**llama.cpp 起動アシスタント**に進みます。

1. llama.cpp Releases を開き、使用するプラットフォーム用の `llama-server.exe` をダウンロードします。
2. `llama-server.exe` と GGUF モデルのパスを指定します。
3. モードとプリセットを選びます。まずは自動または 8 GB GPU プリセットを試してください。
4. llama-server を起動します。
5. `/v1/models` をテストします。成功すると翻訳設定が自動入力されます。
6. 翻訳テストを行い、結果を確認します。

問題がある場合は、以下を確認してください。

- VRAM が不足する場合は、`gpu-layers` を下げるか、低 VRAM または CPU のプリセットに切り替えます。
- ポートが使用中の場合は、`port` を変えるか、使用中のプロセスを終了します。
- ローカルで認証を設定していない場合は、`API Key` に `local` など任意の値を入力できます。

手動で起動する場合は、PowerShell で `llama-server.exe` のフォルダーを開き、モデルのパスを自分の環境に合わせて実行します。

```
llama-server.exe --host 0.0.0.0 --port 8080 --model E:\LLM\sakura-7b-qwen2.5-v1.0-iq4xs.gguf -c 2048  -n 512 --gpu-layers 99 --batch-size 512 --ubatch-size 256 --threads 6 --cache-type-k q8_0  --cache-type-v q8_0  --no-mmap --mlock --flash-attn 'on'
```

Base URL には以下を設定します。

```
http://127.0.0.1:8080/v1
```

モデル名は通常、ローカルの GGUF ファイル名です。`http://127.0.0.1:8080/v1/models` を開いて確認することもできます。

![](assets/LLM设置.jpg)

Ctrl/Cmd+P で「翻訳」を検索し、欠けている中国語タイトルやあらすじを補完するか、既存の中国語訳を置き換えるかを選択します。

## データのバックアップ { #_16 }

バックアップには全データのバックアップと軽量バックアップがあります。

### WebDAV クラウドバックアップ（Windows） { #webdav-windows }

**設定 → データベース**で WebDAV クラウドバックアップを設定できます。

- `Base URL`、`Remote Root`、`Profile`、タイムアウトの秒数を入力して保存します。
- 認証情報を保存するボタンを押し、WebDAV のユーザー名とパスワードを入力します。
- 認証情報は Windows 資格情報マネージャーに保存されます。
- 接続テストで接続を確認できます。
- バックアップ後の自動アップロードをオンにすると、ローカルバックアップの作成後に WebDAV にアップロードします。
- アップロードが失敗しても、作成済みのローカルバックアップは利用できます。
- リモートのバックアップを閲覧したり、ダウンロードして復元したりできます。
