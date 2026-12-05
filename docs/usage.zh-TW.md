
## 下載軟體 { #_1 }

![下載軟體](assets/下载软件.JPG) 把下面的外掛也下載了。

## 安裝橋接器與瀏覽器外掛 { #_2 }

### 啟動橋接器 { #_3 }

![](assets/mosic.jpg)
上面指定好下載的橋接器，然後點選自啟就可以了。


這裡以「本地載入已解壓擴充套件」為主，不需要商店賬號。三種瀏覽器可以同時安裝，但**建議只啟用一種進行自動採集**，避免重複開啟頁面。
### Firefox 外掛 { #firefox }

1. 開啟 Firefox，位址列輸入：`about:debugging#/runtime/this-firefox`
2. 點選頁面中的 **「臨時載入附加元件」**（或「Load Temporary Add-on」）。
3. 在檔案選擇對話方塊中，定位到倉庫目錄下：`extensions/firefox_capture/manifest.json`，選中並開啟。
4. 右上角會出現 `DarkEye Capture` 圖示：
   - 看到圖示說明載入成功。
   - 關閉瀏覽器或重啟後需要**重新臨時載入**

![](assets/firefox.JPG)
![](assets/choosefile_firefox.JPG)


### Chrome 外掛 { #chrome }

1. 開啟 Chrome，位址列輸入：`chrome://extensions/`
2. 右上角開啟 **「開發者模式」**。
3. 點選左上角 **「載入已解壓的擴充套件程式」**（Load unpacked）。
4. 在檔案選擇對話方塊中，選擇目錄：`extensions/chrome_capture`，然後確認。
5. 在擴充套件列表中確認：
   - 出現 `DarkEye Capture`，且開關為開啟狀態。
   - 點選「詳情」可以看到：
     - 背景頁型別為 *Service Worker*；
     - 有一個 Offscreen 文件在執行（用於接收軟體端下發的自動採集指令）。

![](assets/chrome.JPG)
![](assets/choosefile.JPG)

### Edge 外掛 { #edge }

Edge 基於 Chromium，可以直接複用 `extensions/chrome_capture` 目錄：

1. 開啟 Edge，位址列輸入：`edge://extensions/`
2. 左下角開啟 **「開發人員模式」**（Developer mode）。
3. 點選 **「載入解壓縮的擴充套件」**（Load unpacked）。
4. 在檔案選擇對話方塊中，選擇目錄：`extensions/chrome_capture`，然後確認。
5. 在擴充套件列表中確認 `DarkEye Capture` 已啟用。

> 提示：
> - 若你只想讓 **Firefox 自動採集**，可以在 Chrome / Edge 中關閉 `DarkEye Capture` 擴充套件的開關；
> - 若只想用 **Chrome/Edge 自動採集**，可以在 Firefox 的附加元件管理中禁用 `DarkEye Capture`，避免多個瀏覽器同時響應同一條爬蟲指令。

![](assets/edge.JPG)
![](assets/choosefile.JPG)


## 如何新增新作品資訊 { #_4 }
目前有 三種主要方式，普通使用者推薦第 1 種。

### 方式一：用瀏覽器外掛採集（推薦） { #_5 }
適合：你平時在 javdb / javlibrary / javtxt 上逛片子。

步驟：

確保：
DarkEye 軟體已啟動
Firefox 外掛已載入（上一節的步驟）
在 Firefox 開啟其中任意一個網站，例如 javdb

![](assets/javdb.JPG)
在網頁上瀏覽某個作品詳情頁

![](assets/javdb_detail.JPG)
如果外掛與軟體都正常啟動，軟體有收藏按鈕懸浮於作品上，點選收藏開始開始爬取該作品的資訊，寫入本地資料庫。

現在爬蟲採用瀏覽器爬蟲，會彈出javlib，需要先手動過反爬。第一次訪問 javlibrary 時，可能會被 Cloudflare 擋一下，手動點一次透過即可，之後約 20 分鐘內都不需要再過盾。採集的內容包括：釋出時間、導演、中/日文標題、劇情簡介、女優、男優、標籤、封面等。


### 方式二：從本地影片反向識別 { #_6 }

適合：你本地已經有大量影片，希望讓軟體儘量自動識別番號併入庫。

在軟體中開啟：設定 -> 影片
新增你存放影片的資料夾路徑（可以多個）
在路徑列表下方點選「掃描本地影片提取番號並錄入資料庫」。

![](assets/扫描视频.jpg)
軟體會：

掃描你設定的資料夾

從檔名中嘗試提取番號,把識別到的結果放入爬蟲佇列，慢慢去網上補全資訊（約 20 秒一次請求）

重要提示：

測試下來大概連續100次爬蟲會觸發javdb的反爬，然後就不行了。如果有上千部片子，掛半小時休息半小時，然後慢慢爬。

這一步的識別準確度目前不高，只是幫你省一點力氣。

建議在作品列表中右鍵點選番號，開啟修改頁手動檢查和修正關鍵資訊。


### 方式三：純手動新增番號 { #_7 }

適合：看到一個想記下來的番號，或者需要補錄特別的作品。

在軟體任何地方按下快捷鍵：W
會彈出「批次錄入與補全作品」視窗
![](assets/add_work.JPG)
輸入標準的番號一定要大寫，然後點選新增，爬蟲會自動的去整理


### 匯入 mdcz nfo檔案 { #mdcz-nfo }

![](assets/mdcznfo导入.jpg)
在設定的這個介面，可以現在影片地址上加入，然後掃描匯入就行。


### 匯入jedio NFO檔案 { #jedio-nfo }

標準NFO檔案的格式參考 https://kodi.wiki/view/NFO_files/Templates 其中的movie

舉例單個的nfo的格式要是這個樣子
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

這樣子就可以匯入進來。

在設定->匯入單個NFO資料



### 從Jvedio把資料轉過來 { #jvedio }
目前感謝[4965898](https://github.com/4965898)老哥寫了指令碼，透過執行指令碼可以把Jvedio的資料匯出nfo，然後匯入本軟體

https://raw.githubusercontent.com/de4321/darkeye/refs/heads/main/scripts/jvideo2nfo.py

瀏覽器開啟後右鍵儲存py檔案

或者開啟倉庫位置在scripts/jvideo2fno.py 下載下來

修改下面的兩個位置
![](assets/jvedio2nfo.jpg)

使用Python執行指令碼，產生一個包含nfo的聞資料夾

然後透過方式四匯入本軟體就行了。


## 作品資訊不完整？ { #_8 }
比如沒有封面的，沒有標題的，還有fc2那種啥都沒有的，因為爬蟲的網站沒有對應的資訊。此時可以右鍵點選進入編輯區
![](assets/作品信息不完整.JPG)

點選下面的四個連結看看有沒有資訊，如果沒有就代表爬蟲無這部作品的資訊源，如果有代表爬蟲有問題或者是網路問題，此時可以在左邊的爬蟲區補資料。
![](assets/外部链接区.JPG)

## 如何補充快速缺失的資訊？ { #_9 }

這裡缺失的資訊是目標網站有的，但是因為網路問題沒有爬到，然後可以補充，網站上沒有的東西只能手動修改。

按W鍵，彈出下面的介面
![](assets/补充缺失信息.jpg)

在右側選擇要補充的資訊，然後點選漏斗就行了，注意建議左側排除那些沒有資訊的，比如FC2等等。

會判斷哪個欄位是缺少的，然後爬蟲爬好後只覆蓋缺少的欄位。欄位之間的關係是或。比如影片A只缺少了時長，影片B只缺少了片商，如果此時選了時長和片商，則會把A和B都新增到爬蟲裡面去，然後最後只更新A的時長和B的片商，其他原本有的不會被覆蓋。

如果要覆蓋原來的，那麼就只能點選到作品編輯頁，透過這個爬蟲去爬取，會覆蓋，供你確認。


## 如何修改作品資訊？ { #_10 }

![](assets/作品页.jpg)
- 點選番號可複製

- 左鍵點選是跳轉作品詳情頁

- 右鍵點選是跳轉作品修改頁

![](assets/作品修改页.jpg)
1. 封面欄可點選找本地的圖片或者直接把javlib的圖片拖進來，右鍵可以開啟本地的圖片位置

2. 外部導航可以導航到不同的網站

3. 可選爬蟲，爬後會更新這個頁面，更新後有橙框提示並可提交修改

4. 女優選擇器

5. 男優選擇器

6. 基礎資訊

7. 可跳轉到詳情頁

8. 提交按鈕

9. 標籤選擇器，左欄是標籤

10. 關係圖，可點選跳轉

11. 編輯區，可寫感受，影評，然後可透過`[[ ]]` 連結到其他的作品，並在力導向圖區中顯示。

修改可以自由的編輯，主要是這個爬蟲區

![](assets/爬虫区.JPG)
這個爬蟲區可以補充資訊，如果這個資訊是網上有的只是因為網路問題沒下來，選合適的，然後點選下載。更新後會有橙色的提示。然後可以提交併修改。


## 如何修改女優資訊？ { #_11 }
當你看見大量的灰色按鈕時？不要慌，按 Ctrl/Cmd+P，選擇「更新標記需要更新的女優資料」。爬蟲會自動處理，但是爬蟲不是萬能的會有問題，比如遇到下面的奇怪的情況。左鍵進入
![](assets/女优区.jpg)

右鍵進入作品編輯區
![](assets/更新女优2.jpg)

在下面的女優選擇區把奇怪的東西全移出，然後儲存。
![](assets/更新女优3.jpg)

然後回到這個奇怪的女優區，右鍵進入編輯
![](assets/更新女优4.jpg)

點選刪除按鈕，把女優刪除
![](assets/更新女优5.jpg)

## 女優爬蟲後還是灰色的？ { #_12 }
說明要麼是錯誤爬蟲，要麼是遇到搜尋結果很多的情況了，右鍵點選編輯
![](assets/爬虫后灰色女优.jpg)

點選跳轉
![](assets/手动选择女优1.jpg)

選擇正確的女優，點選
![](assets/手动选择女优2.jpg)

如果裝了外掛，右下角會有一個採集按鈕，點選
![](assets/手动选择女优3.jpg)

採集後資訊會更新到面板上，然後點選提交就行，右邊的中文需要自己慢慢編輯，最頂上的就是有優先顯示的。現在預設顯示的名字是cn最上面一欄，現在就是白石もも
![](assets/手动选择女优4.jpg)



## 男優是灰的？ { #_13 }
這個沒有辦法，只能手動收集資訊。



## 自定義外部連結 { #_14 }
現在的外部連結是json驅動的

![](assets/自定义编辑外链1.JPG)


要自定義，就開啟`data/crawler_nav_buttons.json`這個json檔案
![](assets/自定义编辑外链2.JPG)

單個的例子，包括名字，要跳轉的url與description,包括{serial}特殊記號，有了這個記號，就會從當前頁面中取出這個番號輸入
```
  {
    "name": "javtxt",
    "url": "https://javtxt.com/search?type=id&q={serial}",
    "description": "获得故事与标题，但是没有封面"
  },
```

下一個例子,有的網站只接受fanza的那個id比如ipx00247查詢的，就多加一行`"serial_transform": "fanza",`
```
  {
    "name": "fanza",
    "url": "https://www.dmm.co.jp/search/=/searchstr={serial}/limit=30/sort=rankprofile",
    "serial_transform": "fanza",
    "description": "fanza售卖网站，非日本本土，需日本vpn且特殊插件才能访问"
  },
```

強烈建議把這個例子加上可以更好的幫你定位大圖，老使用者需要手動新增。
```
  {
    "name": "fanza大图封面",
    "url": "https://awsimgsrc.dmm.co.jp/pics_dig/digital/video/{serial}/{serial}pl.jpg",
    "serial_transform": "fanza",
    "description": "fanza大图封面可能链接"
  },
```


## LLM翻譯的使用 { #llm }
當選擇LLM翻譯時，爬蟲會自動拋棄中文標題與故事，根據日文標題與故事自動翻譯，而且不會降級成Google，失敗就是空的，這一點後面補充就行了。

### 外購API { #api }
這個有錢就可以現在是相容OpenAi的

### 本地搭建（推薦） { #_15 }

以本地有張5060(8G)為例。
使用llama.cpp或者ollama
下載已經編譯好的版本，沒有顯示卡的選擇純cpu推理，有顯示卡的選擇對應cuda版本或者vulkan

https://github.com/ggml-org/llama.cpp/releases

下載gguf模型

https://huggingface.co/SakuraLLM/Sakura-7B-Qwen2.5-v1.0-GGUF/tree/main
或者下面的這個，下面的模型更大更新，效果更好。
https://huggingface.co/SakuraLLM/Sakura-14B-Qwen3-v1.5-GGUF

下載q4量化的gguf檔案，或者其他的LLM大模型，現在更強可以下載更大的。小的下載更好的

#### llama.cpp { #llamacpp }

先在軟體中開啟「設定 → 外部翻譯服務」，進入 **llama.cpp 輔助啟動**：

1. 點選 `打开 llama.cpp Releases` 下載對應平臺的 `llama-server.exe`
2. 填寫 `llama-server.exe` 與 `GGUF 模型` 路徑
3. 選擇模式與預設（推薦先用 `自动(推荐)` 或 `8G 显卡预设`）
4. 點選 `启动 llama-server`
5. 點選 `测试 /v1/models`，確認服務可用後會自動回填翻譯配置
6. 回到上方點 `测试翻译` 驗證效果

排障建議：

- 視訊記憶體不足：先降低 `gpu-layers`，或改用 `低显存预设/CPU 预设`
- 埠占用：改 `port` 或關閉佔用程式
- 本地模式 `API Key` 可以隨便填（例如 `local`）

如果你習慣命令列，繼續看下面的手動命令方式。

執行引數

在powershell中，定位到編譯好的llama-server.exe的位置，修改下面`E:\LLM\sakura-7b-qwen2.5-v1.0-iq4xs.gguf`這個具體模型的位置，然後執行
```
llama-server.exe --host 0.0.0.0 --port 8080 --model E:\LLM\sakura-7b-qwen2.5-v1.0-iq4xs.gguf -c 2048  -n 512 --gpu-layers 99 --batch-size 512 --ubatch-size 256 --threads 6 --cache-type-k q8_0  --cache-type-v q8_0  --no-mmap --mlock --flash-attn 'on'
```

按照入下設定

BaseURL輸入
```
http://127.0.0.1:8080/v1
```
模型的名字一般就是本地那個gguf的名字
或者可以在瀏覽器輸入`http://127.0.0.1:8080/v1/models`檢視模型的名字

![](assets/LLM设置.jpg)

其中本地執行時沒密碼，隨便輸入一個，然後測試一下翻譯的好壞。

按 Ctrl/Cmd+P，搜尋「翻譯」，選擇「補譯缺失的中文標題 / 簡介」或「覆蓋已有中文標題 / 簡介」。




## 資料備份 { #_16 }
資料備份分全量資料與精簡備份

### WebDAV 雲備份（Windows） { #webdav-windows }

在 `设置 -> 数据库` 頁面新增了 WebDAV 雲備份配置區。

- 先配置 `Base URL`、`Remote Root`、`Profile`、`超时秒数` 並儲存。
- 點選 `保存凭据`，輸入 WebDAV 使用者名稱和密碼。
- 憑據不會寫入 `settings.ini`，而是寫入 Windows Credential Manager。
- 可透過 `测试连接` 驗證可用性。
- 勾選 `备份后自动上传` 後，本地備份成功會自動嘗試上傳到 WebDAV。
- 上傳失敗不會影響本地備份檔案的成功生成。
- 可使用 `浏览云端备份` 檢視遠端備份，或透過 `从云端下载并恢复` 執行恢復。
