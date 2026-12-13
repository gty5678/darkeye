## 安裝橋接器與瀏覽器外掛 { #_2 }

### 啟動橋接器 { #_3 }

![](../resources/mosic.jpg)

橋接程式隨應用程式提供，使用預設設定即可。若要使用另外下載的橋接程式，請指定其位置並啟用自動啟動。


這裡以「本地載入已解壓擴充套件」為主，不需要商店賬號。三種瀏覽器可以同時安裝，但**建議只啟用一種進行自動採集**，避免重複開啟頁面。

安裝包隨附已解壓縮的擴充功能。Windows 的 `extensions` 與 `Darkeye.exe` 位於同一目錄。macOS 上，開啟 DMG 或解壓縮可攜版 ZIP 後，`extensions` 與 `Darkeye.app` 位於同一目錄。使用 DMG 時，請先將 `extensions` 拷貝到本機再載入，退出 DMG 後瀏覽器仍可存取擴充功能。

### Firefox 外掛 { #firefox }

1. 開啟 Firefox，位址列輸入：`about:debugging#/runtime/this-firefox`
2. 點選頁面中的 **「臨時載入附加元件」**（或「Load Temporary Add-on」）。
3. 在檔案選擇視窗中，開啟 `extensions/firefox_capture/manifest.json`。
4. 右上角會出現 `DarkEye Capture` 圖示：
   - 看到圖示說明載入成功。
   - 關閉瀏覽器或重啟後需要**重新臨時載入**

![](../resources/firefox.JPG)

![](../resources/choosefile_firefox.JPG)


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

![](../resources/chrome.JPG)

![](../resources/choosefile.JPG)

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

![](../resources/edge.JPG)

![](../resources/choosefile.JPG)

## 安裝封面超解析度服務 { #cover-upscaling }

依照 [SRkit 專案說明](https://github.com/gty5678/SRkit) 準備模型權重並從原始碼啟動服務，或使用為本機平台建置的執行檔。在 DarkEye 的「設定 → 外部超解析度服務」中設定服務網址。本機預設網址為 `http://127.0.0.1:8443/v1/upscale`。

## 如何新增新作品資訊 { #_4 }

下列前三種方式可新增作品，也可以透過 NFO 匯入。一般使用者建議先用第 1 種。

### 方式一：用瀏覽器外掛採集（推薦） { #_5 }
適合：你平時在 javdb / javlibrary / javtxt 上逛片子。

步驟：

確保：
DarkEye 軟體已啟動
Firefox 外掛已載入（上一節的步驟）
在 Firefox 開啟其中任意一個網站，例如 javdb

![](../resources/javdb.JPG)

在網頁上瀏覽某個作品詳情頁

![](../resources/javdb_detail.JPG)

![瀏覽器擴充功能連動範例](../resources/capture.JPG)

如果外掛與軟體都正常啟動，軟體有收藏按鈕懸浮於作品上，點選收藏開始開始爬取該作品的資訊，寫入本地資料庫。

現在爬蟲採用瀏覽器爬蟲，會彈出javlib，需要先手動過反爬。第一次訪問 javlibrary 時，可能會被 Cloudflare 擋一下，手動點一次透過即可，之後約 20 分鐘內都不需要再過盾。採集的內容包括：釋出時間、導演、中/日文標題、劇情簡介、女優、男優、標籤、封面等。


### 方式二：從本地影片反向識別 { #_6 }

適合：你本地已經有大量影片，希望讓軟體儘量自動識別番號併入庫。

在軟體中開啟：設定 -> 影片
新增你存放影片的資料夾路徑（可以多個）
在路徑列表下方點選「掃描本地影片提取番號並錄入資料庫」。

![](../resources/扫描视频.jpg)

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
會彈出「添加作品與補全資訊」視窗

![](../resources/add_work.JPG)

輸入標準的番號一定要大寫，然後點選新增，爬蟲會自動的去整理


### 方式四：匯入 NFO { #nfo-import }

#### 匯入 mdcz nfo檔案 { #mdcz-nfo }

![](../resources/mdcznfo导入.jpg)

在設定的這個介面，可以現在影片地址上加入，然後掃描匯入就行。


#### Jvedio / Kodi NFO 範例 { #jedio-nfo }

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

在「設定 → NFO」中選擇 Jvedio 匯入入口。見下方[匯入 Jvedio NFO](#jvedio)。

#### 匯入 Jvedio NFO { #jvedio }

準備好 Jvedio 或 Kodi 格式的 `.nfo` 檔案，在設定中搜尋「Jvedio NFO」。可匯入單一檔案、遞迴匯入選取的資料夾，或掃描「影片」中已設定的路徑。Jvedio、Kodi 和 MDCZ 的單一檔案與批次匯入都可以選擇匯入模式。

| 模式 | 處理方式 |
| --- | --- |
| 僅新增 | 新增資料庫中尚未收錄的作品。 |
| 補齊缺漏 | 新增作品，並為已收錄作品補齊空白欄位和空的關聯清單。 |
| 合併資料 | 採用 NFO 提供的非空白標題、劇情、導演、發行日期、備註、片長、廠商、發行商和系列，並加入新的演職員、標籤和劇照。既有封面會保留。 |
| 預覽差異 | 比較本機值與 NFO 值。此模式為唯讀。 |

預先檢查會彙整新增、已存在、衝突及無效檔案。選取一筆記錄即可查看檔案路徑、欄位差異與預計執行的操作。多份 NFO 使用同一番號時，該番號的檔案會列為衝突並略過。確認匯入後才會寫入資料庫。

### 方式五：從其他軟體的資料庫匯入 { #database-import }

如需直接從其他開放原始碼軟體的資料庫匯入，可在 [GitHub Issues](https://github.com/gty5678/darkeye/issues) 提出需求。

## 匯出作品 NFO { #nfo }

開啟「設定 → NFO → 選擇作品匯出 NFO」，選擇 Kodi、Jellyfin / Emby、Jvedio 或 MDCZ。可依番號或標題搜尋、逐部勾選，也可按「勾選目前結果」。更換搜尋詞後仍會保留先前的勾選。

確認後選擇輸出資料夾，每部作品會產生一個 `番號.nfo`。已有同名檔案時會略過。供媒體庫使用時，請將 NFO 放進對應影片的資料夾，並依播放器的命名規則命名。NFO 的圖片欄位會儲存圖片位置。跨裝置使用本機圖片時，媒體伺服器也必須能存取這些路徑。

## 作品資訊不完整？ { #_8 }

若缺少封面、標題，或像某些 FC2 作品一樣沒有擷取到資訊，可在作品上按右鍵開啟編輯頁。

開啟下方四個外部連結，查看網站是否有資料。若各站都沒有資料，表示爬蟲沒有可用的來源。若網站有資料，可能是爬蟲或網路出了問題。可在左側的爬蟲區補齊該部作品的資料，結果會寫回作品資訊頁。

![](../resources/外部链接区.JPG)

## 如何補充快速缺失的資訊？ { #_9 }

這裡缺失的資訊是目標網站有的，但是因為網路問題沒有爬到，然後可以補充，網站上沒有的東西只能手動修改。

按W鍵，彈出下面的介面

![](../resources/补充缺失信息.jpg)

在右側選擇要補充的資訊，然後點選漏斗就行了，注意建議左側排除那些沒有資訊的，比如FC2等等。

會判斷哪個欄位是缺少的，然後爬蟲爬好後只覆蓋缺少的欄位。欄位之間的關係是或。比如影片A只缺少了時長，影片B只缺少了片商，如果此時選了時長和片商，則會把A和B都新增到爬蟲裡面去，然後最後只更新A的時長和B的片商，其他原本有的不會被覆蓋。

如果要覆蓋原來的，那麼就只能點選到作品編輯頁，透過這個爬蟲去爬取，會覆蓋，供你確認。


## 如何修改作品資訊？ { #_10 }

![](../resources/作品页.jpg)

- 點選番號可複製

- 左鍵點選是跳轉作品詳情頁

- 右鍵點選是跳轉作品修改頁

![](../resources/作品修改页.jpg)

![編輯介面](../resources/edit.jpg)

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

![](../resources/爬虫区.JPG)

這個爬蟲區可以補充資訊，如果這個資訊是網上有的只是因為網路問題沒下來，選合適的，然後點選下載。更新後會有橙色的提示。然後可以提交併修改。


## 如何修改女優資訊？ { #_11 }
當你看見大量的灰色按鈕時？不要慌，按 Ctrl/Cmd+P，選擇「更新標記需要更新的女優資料」。爬蟲會自動處理，但是爬蟲不是萬能的會有問題，比如遇到下面的奇怪的情況。左鍵進入

![](../resources/女优区.jpg)

![女優](../resources/actress.jpg)

右鍵進入作品編輯區

![](../resources/更新女优2.jpg)

在下面的女優選擇區把奇怪的東西全移出，然後儲存。

![](../resources/更新女优3.jpg)

然後回到這個奇怪的女優區，右鍵進入編輯

![](../resources/更新女优4.jpg)

點選刪除按鈕，把女優刪除

![](../resources/更新女优5.jpg)

## 女優爬蟲後還是灰色的？ { #_12 }
說明要麼是錯誤爬蟲，要麼是遇到搜尋結果很多的情況了，右鍵點選編輯

![](../resources/爬虫后灰色女优.jpg)

點選跳轉

![](../resources/手动选择女优1.jpg)

選擇正確的女優，點選

![](../resources/手动选择女优2.jpg)

如果裝了外掛，右下角會有一個採集按鈕，點選

![](../resources/手动选择女优3.jpg)

採集後資訊會更新到面板上，然後點選提交就行，右邊的中文需要自己慢慢編輯，最頂上的就是有優先顯示的。現在預設顯示的名字是cn最上面一欄，現在就是白石もも

![](../resources/手动选择女优4.jpg)



## 男優的頭像是灰色的？ { #_13 }
這個沒有辦法，只能手動收集資訊。



## 自定義外部連結 { #_14 }
現在的外部連結是json驅動的

![](../resources/自定义编辑外链1.JPG)


要自定義，就開啟`data/crawler_nav_buttons.json`這個json檔案

![](../resources/自定义编辑外链2.JPG)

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

![](../resources/LLM设置.jpg)

其中本地執行時沒密碼，隨便輸入一個，然後測試一下翻譯的好壞。

按 Ctrl/Cmd+P，搜尋「翻譯」，選擇「補譯缺失的中文標題 / 簡介」或「覆蓋已有中文標題 / 簡介」。

## 工作區 { #workspace }

Windows 使用 Ctrl，macOS 使用 Cmd。按 Ctrl/Cmd+O 搜尋、Ctrl/Cmd+P 開啟命令面板，按 `Ctrl+,` 或 `Cmd+,` 開啟設定。快捷鍵可在「設定 → 快捷鍵」修改。

- 在「設定」→「導航欄」中可以選擇左側導航欄顯示的入口，也可以關閉整條導航欄。各入口預設顯示，修改即時生效並自動儲存。
- 在「設定」→「邊欄」中可以分別設定左右邊欄的展開／收起按鈕，以及焦點離開時是否自動收起。已有的自動收起設定會作為兩側的初始值。
- Ctrl/Cmd+O 支援按姓名、別名、番號或標題搜尋，也能查詢標籤、片商、廠牌、系列和導演。選擇男優、片商、廠牌、系列或導演時，開啟 DVD 瀏覽並應用對應篩選。搜尋框為空時顯示最近開啟的最多 9 個實體。“檢視全部搜尋結果”會開啟獨立搜尋標籤。
- Ctrl/Cmd+P 無需輸入即可瀏覽所有可用的頁面和命令。輸入「平鋪瀏覽」「統計」或「標籤管理」等名稱可直接篩選。也可用「商店」「通知」「軟刪除」等舊名稱找到新入口。
- 輸入「批次」可查詢維護命令。選擇命令後在當前工作區執行，重新開啟命令面板可檢視任務狀態。
- 在命令面板搜尋「恢復預設工作區佈局」可選「預設」或「純瀏覽」。預設佈局的中間上方是 DVD 瀏覽、平鋪瀏覽、女演員和男演員共用的標籤組，下方是作品時間軸。純瀏覽的中間只有 DVD 瀏覽，左欄是作品過濾器，右欄上方是動態關係圖，下方是跟隨切換的女演員詳情。切換時會關閉預設之外的標籤，未儲存的編輯可儲存、放棄或取消切換。
- 方向鍵選擇結果，Enter 確認，Escape 或焦點離開彈窗時關閉。
- 作品詳情在 DVD 瀏覽中定位並展開。從作品詳情開啟劇照時，標籤標題顯示為「番號 · 劇照」。人物獨立頁、編輯器和劇照按實體 ID 開啟。
- 在命令面板開啟「作品過濾器」標籤頁。篩選條件和排序同時應用到平鋪瀏覽和 DVD 瀏覽。
- 拖動標籤到內容區邊緣分屏，拖到另一個標籤組中合併；右鍵標籤提供批次關閉及移動操作。
- 按 `X` 或 Ctrl/Cmd+W 關閉目前的分頁。在文字輸入框中仍可輸入 `X`。
- 瀏覽工作區時，預設用 `gt` / `gT` 循環切換目前窗格的下一個 / 上一個分頁，用 `gw` / `gW` 按版面順序循環切換窗格。`gb` 回到上一個啟用的分頁，也可跨窗格切換。先按 `g`，在 1.5 秒內按下第二鍵。輸入框和編輯器內仍可輸入這些字母。可在「設定 → 快速鍵」更改或還原預設鍵位。
- 在 DVD 瀏覽、平鋪瀏覽、男演員和女演員頁面，按 `j` 向下、`k` 向上，長按可連續捲動。可用滑鼠滾輪或中鍵拖曳橫移 DVD 架，此時已取出的 DVD 會自動收回。按住右鍵拖曳可旋轉視角。可在「設定 → 快捷鍵」修改這兩個按鍵。
- 篩選、排序或收藏變更時，附近的 DVD 會平滑移到新位置。數量變化較大時，書架畫面會交叉淡入淡出。如果選取的 DVD 仍在結果中，就會留在原本的展示位置。
- 啟動時從配置目錄的 `workspace-v2.json` 恢復佈局、標籤順序和活動頁。如果檔案缺失或格式不受支援，就開啟預設工作區。退出時儲存當前佈局。關閉最後一個標籤後，空工作區會提示兩個快捷鍵。
- 標籤管理、片商管理、廠牌管理、系列管理、資料彙總、資料品質中心、個人記錄、批次移入回收站和回收站均可透過 Ctrl/Cmd+P 開啟。
- 標籤切換與拖動保留頁面的篩選和滾動狀態。
- 在導航欄或命令面板開啟「動態關係圖」。關係圖隨活動頁面和篩選更新。在平鋪瀏覽中清空作品篩選即可檢視全部作品及其關聯節點。
- 在 Ctrl/Cmd+P 中開啟「作品時間軸」，可拖動標籤分屏。焦點切到女演員詳情或編輯頁時，時間軸顯示該演員參與的作品。焦點切到平鋪瀏覽或 DVD 瀏覽時，時間軸隨篩選顯示完整結果。操作時間軸時會保留最近關聯的頁面，點選作品標記可在 DVD 瀏覽開啟作品。
- 連動結果更新時，時間軸會自動縮放至目前作品的發行日期範圍。若結果中有發行日期未知的作品，可按「日期未知」直接跳到這些標記。滑鼠滾輪會以游標為中心縮放。使用觸控板雙指滑動、按住左鍵拖曳空白處，或以中鍵拖曳，即可平移。
- 「女演員詳情（跟隨切換）」複用同一個詳情標籤。「女演員詳情（獨立頁）」可把指定演員單獨開啟。
- 人物和作品編輯頁關閉時支援儲存、放棄和取消；應用退出也會先執行關閉檢查。

### 瀏覽、整理與統計

![收藏](../resources/dvd.jpg)

![展開](../resources/dvd2.jpg)

![多作品](../resources/mutiwork.jpg)

- 在「作品展廳」按重新整理更換展示作品，按封面即可在「DVD 瀏覽」開啟作品。平鋪瀏覽和 DVD 瀏覽共用「作品篩選器」的篩選和排序。
- 從命令面板開啟「作品標籤管理」「片商管理」或「廠牌管理」維護中繼資料。「資料品質中心」彙整已收錄作品的資訊完整度、缺少的檔案、疑似重複的人物、未分類標籤及關聯問題。選取問題後可開啟對應的作品、人物或標籤編輯器。
- 開啟「資料彙總」可查看、搜尋和匯出作品及人物的 CSV。「資料品質中心」提供「擷取任務」「批次移入回收站」和「回收站」入口。
- 統計、館藏概覽、最喜愛的女演員和個人紀錄熱圖都可獨立開啟與停駐。動態關係圖的節點可點選跳轉。知識庫可瀏覽和編輯本機 Markdown 文件。

其他預設快捷鍵：`W` 新增作品，`M`、`A`、`L` 分別新增自慰、晨勃與性生活紀錄，`H` 開啟線上幫助。

在女演員或男演員列表按 `C`，可儲存已載入的人物卡片截圖。截圖不含篩選列。在女演員詳細資料頁按 `C` 可儲存詳細資料卡片截圖。

點擊導覽列的「線上幫助」會在瀏覽器開啟使用手冊。也可以在命令面板選擇「線上幫助」或「離線幫助」，離線幫助會在應用程式內開啟隨軟體附帶的文件。

#### DVD 鍵盤瀏覽

| 按鍵 | 書脊瀏覽 | DVD 展示 |
| --- | --- | --- |
| ← / → | 移動一張書脊 | 查看上一張 / 下一張 |
| ↑ / ↓ | — | 回到上一個 / 前往下一個已開啟的作品（盒子打開時） |
| PageUp / PageDown | 移動一個畫面 | 向前 / 向後跳一組 |
| Enter | 抽出目前的目標 | 打開或關上盒子 |
| Esc | 取消書脊選取提示 | 將 DVD 放回書架 |
| Home / End | 定位到第一張 / 最後一張書脊 | 展示第一張 / 最後一張 DVD |

DVD 場景取得鍵盤焦點後即可使用這些按鍵。用鍵盤移動書架時，目標書脊會略微前移。Enter 會抽出書架定位處的 DVD。展示時可以連續切換，每張新 DVD 都以盒蓋關閉的狀態顯示。每組的步長與書架的一個畫面寬度對應。
