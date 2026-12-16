

## 安装桥接器与浏览器插件 { #_2 }

### 启动桥接器 { #_3 }

![](../resources/mosic.jpg)

上面指定好下载的桥接器，然后点击自启就可以了。现在默认是不需要修改的，自带了。

这里以「本地加载已解压扩展」为主，不需要商店账号。三种浏览器可以同时安装，但**建议只启用一种进行自动采集**，避免重复打开页面。

安装包附带已解压的扩展。Windows 上的 `extensions` 与 `Darkeye.exe` 同级。macOS 上，打开 DMG 或解压便携 ZIP 后，`extensions` 与 `Darkeye.app` 同级。如果使用 DMG，请先将 `extensions` 拷贝到本机再加载，弹出 DMG 后浏览器仍可访问扩展。

### Firefox 插件

1. 打开 Firefox，地址栏输入：`about:debugging#/runtime/this-firefox`
2. 点击页面中的 **「临时加载附加组件」**（或「Load Temporary Add-on」）。
3. 在文件选择对话框中，打开 `extensions/firefox_capture/manifest.json`。
4. 右上角会出现 `DarkEye Capture` 图标：
   - 看到图标说明加载成功。
   - 关闭浏览器或重启后需要**重新临时加载**

![](../resources/firefox.JPG)

![](../resources/choosefile_firefox.JPG)


### Chrome 插件

1. 打开 Chrome，地址栏输入：`chrome://extensions/`
2. 右上角开启 **「开发者模式」**。
3. 点击左上角 **「加载已解压的扩展程序」**（Load unpacked）。
4. 在文件选择对话框中，选择目录：`extensions/chrome_capture`，然后确认。
5. 在扩展列表中确认：
   - 出现 `DarkEye Capture`，且开关为开启状态。
   - 点击「详情」可以看到：
     - 背景页类型为 *Service Worker*；
     - 有一个 Offscreen 文档在运行（用于接收软件端下发的自动采集指令）。

![](../resources/chrome.JPG)

![](../resources/choosefile.JPG)

### Edge 插件

Edge 基于 Chromium，可以直接复用 `extensions/chrome_capture` 目录：

1. 打开 Edge，地址栏输入：`edge://extensions/`
2. 左下角开启 **「开发人员模式」**（Developer mode）。
3. 点击 **「加载解压缩的扩展」**（Load unpacked）。
4. 在文件选择对话框中，选择目录：`extensions/chrome_capture`，然后确认。
5. 在扩展列表中确认 `DarkEye Capture` 已启用。

> 提示：  
> - 若你只想让 **Firefox 自动采集**，可以在 Chrome / Edge 中关闭 `DarkEye Capture` 扩展的开关；  
> - 若只想用 **Chrome/Edge 自动采集**，可以在 Firefox 的附加组件管理中禁用 `DarkEye Capture`，避免多个浏览器同时响应同一条爬虫指令。

![](../resources/edge.JPG)

![](../resources/choosefile.JPG)

## 安装封面超分器 { #cover-upscaling }

按 [SRkit 项目说明](https://github.com/gty5678/SRkit) 准备模型权重并从源码启动服务，或使用为本机平台构建的可执行文件。在 DarkEye 的「设置 → 外部超分服务」中配置服务地址。本机默认地址为 `http://127.0.0.1:8443/v1/upscale`。

## 如何添加新作品信息 { #_4 }

下面前三种方法用于添加作品，也可以通过 NFO 导入。普通用户推荐第 1 种。

### 方式一：用浏览器插件采集（推荐） { #_5 }
适合：你平时在 javdb / javlibrary / javtxt 上逛片子。

步骤：

确保：
DarkEye 软件已启动
Firefox 插件已加载（上一节的步骤）
在 Firefox 打开其中任意一个网站，例如 javdb

![](../resources/javdb.JPG)

在网页上浏览某个作品详情页

![](../resources/javdb_detail.JPG)

![浏览器扩展联动示例](../resources/capture.JPG)

如果插件与软件都正常启动，软件有收藏按钮悬浮于作品上，点击收藏开始开始爬取该作品的信息，写入本地数据库。

现在爬虫采用浏览器爬虫，会弹出javlib，需要先手动过反爬。第一次访问 javlibrary 时，可能会被 Cloudflare 挡一下，手动点一次通过即可，之后约 20 分钟内都不需要再过盾。采集的内容包括：发布时间、导演、中/日文标题、剧情简介、女优、男优、标签、封面等。


### 方式二：从本地视频反向识别 { #_6 }

适合：你本地已经有大量视频，希望让软件尽量自动识别番号并入库。

在软件中打开：设置 -> 视频
添加你存放影片的文件夹路径（可以多个）
在路径列表下方点击「扫描本地视频提取番号并录入数据库」。

![](../resources/扫描视频.jpg)

软件会：

扫描你设置的文件夹

从文件名中尝试提取番号,把识别到的结果放入爬虫队列，慢慢去网上补全信息（约 20 秒一次请求）

重要提示：

测试下来大概连续100次爬虫会触发javdb的反爬，然后就不行了。如果有上千部片子，挂半小时休息半小时，然后慢慢爬。

这一步的识别准确度目前不高，只是帮你省一点力气。

建议在作品列表中右键点击番号，打开修改页手动检查和修正关键信息。


### 方式三：纯手动添加番号 { #_7 }

适合：看到一个想记下来的番号，或者需要补录特别的作品。

在软件任何地方按下快捷键：W
会弹出「添加作品与补全信息」窗口

![](../resources/add_work.JPG)

输入标准的番号一定要大写，然后点击添加，爬虫会自动的去整理

### 方式四：导入 NFO { #nfo-import }

#### 导入 mdcz nfo文件 { #mdcz-nfo }

![](../resources/mdcznfo导入.jpg)

在设置的这个界面，可以现在视频地址上加入，然后扫描导入就行。


#### Jvedio / Kodi NFO 示例 { #jedio-nfo }

标准NFO文件的格式参考 https://kodi.wiki/view/NFO_files/Templates 其中的movie

举例单个的nfo的格式要是这个样子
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

这样子就可以导入进来。

在「设置 → NFO」中选择 Jvedio 导入入口。见下方[导入 Jvedio NFO](#jvedio)。

#### 导入 Jvedio NFO { #jvedio }

准备好 Jvedio 或 Kodi 格式的 `.nfo` 文件，在设置中搜索「Jvedio NFO」。可以导入单个文件、递归导入选定文件夹，或扫描「视频」里已配置的路径。Jvedio、Kodi 和 MDCZ 的单文件及批量入口均可选择导入模式。

| 模式 | 处理方式 |
| --- | --- |
| 仅新增 | 添加库中尚未收录的作品。 |
| 补充缺失 | 新增作品，并为已收录作品补齐空白字段和空的关联列表。 |
| 合并数据 | 使用 NFO 提供的非空标题、剧情、导演、发行日期、备注、时长、厂商、发行商和系列，并追加新的演职员、标签和剧照。已有封面会保留。 |
| 预览差异 | 查看本地值与 NFO 值。此模式只读。 |

预检会汇总新增、已存在、冲突和无效文件。点选一条记录可查看文件路径、字段差异及预计操作。有多份 NFO 使用同一番号时，该番号的文件会列为冲突并跳过。确认导入后才写入数据库。

### 方式五：从其他软件的数据库导入 { #database-import }

如需直接从其他开源软件的数据库导入，可在 [GitHub Issues](https://github.com/gty5678/darkeye/issues) 提出需求。

## 导出作品 NFO

打开「设置 → NFO → 选择作品导出 NFO」，选择 Kodi、Jellyfin / Emby、Jvedio 或 MDCZ。可以按番号或标题搜索，逐部勾选，也可以点击「勾选当前结果」。更换搜索词后会保留之前的勾选。

确认后选择输出文件夹，每部作品会生成一个 `番号.nfo`。已有同名文件会跳过。给媒体库使用时，将 NFO 放入对应影片目录，并按播放器的命名规则命名。NFO 中的图片字段保存地址；跨设备使用本地图片时，需要让媒体服务器也能访问这些路径。

## 作品信息不完整？ { #_8 }
比如没有封面的，没有标题的，还有fc2那种啥都没有的，因为爬虫的网站没有对应的信息。此时可以右键点击进入编辑区

点击下面的四个链接看看有没有信息，如果没有就代表爬虫无这部作品的信息源，如果有代表爬虫有问题或者是网络问题，此时可以在左边的爬虫区补数据。这种是单补一部作品数据的，并且会写回信息页。

![](../resources/外部链接区.JPG)

## 如何补充快速缺失的信息？ { #_9 }

这里缺失的信息是目标网站有的，但是因为网络问题没有爬到，然后可以补充，网站上没有的东西只能手动修改。

按W键，弹出下面的界面

![](../resources/补充缺失信息.jpg)

在右侧选择要补充的信息，然后点击漏斗就行了，注意建议左侧排除那些没有信息的，比如FC2等等。

会判断哪个字段是缺少的，然后爬虫爬好后只覆盖缺少的字段。字段之间的关系是或。比如影片A只缺少了时长，影片B只缺少了片商，如果此时选了时长和片商，则会把A和B都添加到爬虫里面去，然后最后只更新A的时长和B的片商，其他原本有的不会被覆盖。

如果要覆盖原来的，那么就只能点击到作品编辑页，通过这个爬虫去爬取，会覆盖，供你确认。


## 如何修改作品信息？ { #_10 }

![](../resources/作品页.jpg)

- 点击番号可复制

- 左键点击是跳转作品详情页

- 右键点击是跳转作品修改页

![](../resources/作品修改页.jpg)

![编辑界面](../resources/edit.jpg)

1. 封面栏可点击找本地的图片或者直接把javlib的图片拖进来，右键可以打开本地的图片位置

2. 外部导航可以导航到不同的网站

3. 可选爬虫，爬后会更新这个页面，更新后有橙框提示并可提交修改

4. 女优选择器

5. 男优选择器

6. 基础信息

7. 可跳转到详情页

8. 提交按钮

9. 标签选择器，左栏是标签

10. 关系图，可点击跳转

11. 编辑区，可写感受，影评，然后可通过`[[ ]]` 链接到其他的作品，并在力导向图区中显示。

修改可以自由的编辑，主要是这个爬虫区

![](../resources/爬虫区.JPG)

这个爬虫区可以补充信息，如果这个信息是网上有的只是因为网络问题没下来，选合适的，然后点击下载。更新后会有橙色的提示。然后可以提交并修改。


## 如何修改女优信息？ { #_11 }
当你看见大量的灰色按钮时？不要慌，按 Ctrl/Cmd+P，选择「更新标记需要更新的女优数据」。爬虫会自动处理，但是爬虫不是万能的会有问题，比如遇到下面的奇怪的情况。左键进入

![](../resources/女优区.jpg)

![女优](../resources/actress.jpg)

右键进入作品编辑区

![](../resources/更新女优2.jpg)

在下面的女优选择区把奇怪的东西全移出，然后保存。

![](../resources/更新女优3.jpg)

然后回到这个奇怪的女优区，右键进入编辑

![](../resources/更新女优4.jpg)

点击删除按钮，把女优删除

![](../resources/更新女优5.jpg)

## 女优爬虫后还是灰色的？ { #_12 }
说明要么是错误爬虫，要么是遇到搜索结果很多的情况了，右键点击编辑

![](../resources/爬虫后灰色女优.jpg)

点击跳转

![](../resources/手动选择女优1.jpg)

选择正确的女优，点击

![](../resources/手动选择女优2.jpg)

如果装了插件，右下角会有一个采集按钮，点击

![](../resources/手动选择女优3.jpg)

采集后信息会更新到面板上，然后点击提交就行，右边的中文需要自己慢慢编辑，最顶上的就是有优先显示的。现在默认显示的名字是cn最上面一栏，现在就是白石もも

![](../resources/手动选择女优4.jpg)



## 男优头像是灰的？ { #_13 }
这个没有办法，只能手动收集信息。



## 自定义外部链接 { #_14 }
现在的外部链接是json驱动的

![](../resources/自定义编辑外链1.JPG)


要自定义，就打开`data/crawler_nav_buttons.json`这个json文件

![](../resources/自定义编辑外链2.JPG)

单个的例子，包括名字，要跳转的url与description,包括{serial}特殊记号，有了这个记号，就会从当前页面中取出这个番号输入
```
  {
    "name": "javtxt",
    "url": "https://javtxt.com/search?type=id&q={serial}",
    "description": "获得故事与标题，但是没有封面"
  },
```

下一个例子,有的网站只接受fanza的那个id比如ipx00247查询的，就多加一行`"serial_transform": "fanza",`
```
  {
    "name": "fanza",
    "url": "https://www.dmm.co.jp/search/=/searchstr={serial}/limit=30/sort=rankprofile",
    "serial_transform": "fanza",
    "description": "fanza售卖网站，非日本本土，需日本vpn且特殊插件才能访问"
  },
```

强烈建议把这个例子加上可以更好的帮你定位大图，老用户需要手动添加。
```
  {
    "name": "fanza大图封面",
    "url": "https://awsimgsrc.dmm.co.jp/pics_dig/digital/video/{serial}/{serial}pl.jpg",
    "serial_transform": "fanza",
    "description": "fanza大图封面可能链接"
  },
```


## LLM翻译的使用 { #llm }
当选择LLM翻译时，爬虫会自动抛弃中文标题与故事，根据日文标题与故事自动翻译，而且不会降级成Google，失败就是空的，这一点后面补充就行了。

### 外购API { #api }
这个有钱就可以现在是兼容OpenAi的

### 本地搭建（推荐） { #_15 }

以本地有张5060(8G)为例。
使用llama.cpp或者ollama
下载已经编译好的版本，没有显卡的选择纯cpu推理，有显卡的选择对应cuda版本或者vulkan

https://github.com/ggml-org/llama.cpp/releases

下载gguf模型

https://huggingface.co/SakuraLLM/Sakura-7B-Qwen2.5-v1.0-GGUF/tree/main
或者下面的这个，下面的模型更大更新，效果更好。
https://huggingface.co/SakuraLLM/Sakura-14B-Qwen3-v1.5-GGUF

下载q4量化的gguf文件，或者其他的LLM大模型，现在更强可以下载更大的。小的下载更好的

#### llama.cpp { #llamacpp }

先在软件中打开「设置 → 外部翻译服务」，进入 **llama.cpp 辅助启动**：

1. 点击 `打开 llama.cpp Releases` 下载对应平台的 `llama-server.exe`
2. 填写 `llama-server.exe` 与 `GGUF 模型` 路径
3. 选择模式与预设（推荐先用 `自动(推荐)` 或 `8G 显卡预设`）
4. 点击 `启动 llama-server`
5. 点击 `测试 /v1/models`，确认服务可用后会自动回填翻译配置
6. 回到上方点 `测试翻译` 验证效果

排障建议：

- 显存不足：先降低 `gpu-layers`，或改用 `低显存预设/CPU 预设`
- 端口占用：改 `port` 或关闭占用程序
- 本地模式 `API Key` 可以随便填（例如 `local`）

如果你习惯命令行，继续看下面的手动命令方式。

运行参数

在powershell中，定位到编译好的llama-server.exe的位置，修改下面`E:\LLM\sakura-7b-qwen2.5-v1.0-iq4xs.gguf`这个具体模型的位置，然后运行
```
llama-server.exe --host 0.0.0.0 --port 8080 --model E:\LLM\sakura-7b-qwen2.5-v1.0-iq4xs.gguf -c 2048  -n 512 --gpu-layers 99 --batch-size 512 --ubatch-size 256 --threads 6 --cache-type-k q8_0  --cache-type-v q8_0  --no-mmap --mlock --flash-attn 'on' 
```

按照入下设置

BaseURL输入
```
http://127.0.0.1:8080/v1
```
模型的名字一般就是本地那个gguf的名字
或者可以在浏览器输入`http://127.0.0.1:8080/v1/models`查看模型的名字

![](../resources/LLM设置.jpg)

其中本地运行时没密码，随便输入一个，然后测试一下翻译的好坏。

按 Ctrl/Cmd+P，搜索「翻译」，选择「补译缺失的中文标题 / 简介」或「覆盖已有中文标题 / 简介」。

## 工作区 { #workspace }

在 Windows 用 Ctrl，在 macOS 用 Cmd。按 Ctrl/Cmd+O 搜索，按 Ctrl/Cmd+P 打开命令面板，按 `Ctrl+,` 或 `Cmd+,` 打开设置。快捷键可在「设置 → 快捷键」修改。

- 在「设置」→「导航栏」中可以选择左侧导航栏显示的入口，也可以关闭整条导航栏。各入口默认显示，修改即时生效并自动保存。
- 在「设置」→「边栏」中可以分别设置左右边栏的展开／收起按钮，以及焦点离开时是否自动收起。已有的自动收起设置会作为两侧的初始值。
- Ctrl/Cmd+O 支持按姓名、别名、番号或标题搜索，也能查找标签、片商、厂牌、系列和导演。选择男优、片商、厂牌、系列或导演时，打开 DVD 浏览并应用对应筛选。搜索框为空时显示最近打开的最多 9 个实体。“查看全部搜索结果”会打开独立搜索标签。
- Ctrl/Cmd+P 无需输入即可浏览所有可用的页面和命令。输入「平铺浏览」「统计」或「标签管理」等名称可直接筛选。也可用「商店」「通知」「软删除」等旧名称找到新入口。
- 输入「批量」可查找维护命令。选择命令后在当前工作区执行，重新打开命令面板可查看任务状态。
- 在命令面板搜索「恢复预设工作区布局」可选「默认」或「纯浏览」。默认布局的中间上方是 DVD 浏览、平铺浏览、女演员和男演员共用的标签组，下方是作品时间轴。纯浏览的中间只有 DVD 浏览、男演员、女演员三个标签，默认显示 DVD 浏览。切换到纯浏览时，两侧边栏自动收起，可手动展开。展开后，左栏是作品过滤器，右栏上方是动态关系图，下方是跟随切换的女演员详情。切换时会关闭预设之外的标签，未保存的编辑可保存、放弃或取消切换。
- 方向键选择结果，Enter 确认，Escape 或焦点离开弹窗时关闭。
- 作品详情在 DVD 浏览中定位并展开。从作品详情打开剧照时，标签标题显示为「番号 · 剧照」。人物独立页、编辑器和剧照按实体 ID 打开。
- 在命令面板打开「作品过滤器」标签页。筛选条件和排序同时应用到平铺浏览和 DVD 浏览。
- 拖动标签到内容区边缘分屏，拖到另一个标签组中合并；右键标签提供批量关闭及移动操作。
- 按 `X` 或 Ctrl/Cmd+W 关闭当前标签。在文本输入框内，`X` 用于输入文字。
- 浏览工作区时，默认用 `gt` / `gT` 循环切换当前窗格内的下一个 / 上一个标签页，用 `gw` / `gW` 按布局顺序循环切换窗格。`gb` 返回上一个激活的标签页，也可以跨窗格切换。先按 `g`，再在 1.5 秒内按第二键。输入框和编辑器内可照常输入这些字母。可在「设置 → 快捷键」修改这些键位或恢复默认键位。
- 在 DVD 浏览、平铺浏览、男演员和女演员页面，按 `j` 向下、`k` 向上，长按可连续滚动。可用鼠标滚轮或中键拖动横移 DVD 架，此时已取出的 DVD 会自动收回。右键拖动可以转动镜头。可在「设置 → 快捷键」修改这两个键位。
- 筛选、排序或收藏变化时，附近的 DVD 会平滑移到新位置，数量变化较大时书架画面会交叉淡入淡出。如果选中的 DVD 仍在结果里，它会留在原来的展示位置。
- 启动时从配置目录的 `workspace-v2.json` 恢复布局、标签顺序和活动页。如果文件缺失或格式不受支持，就打开默认工作区。退出时保存当前布局。关闭最后一个标签后，空工作区会提示两个快捷键。
- 标签管理、片商管理、厂牌管理、系列管理、资料汇总、数据质量中心、个人记录、批量移入回收站和回收站均可通过 Ctrl/Cmd+P 打开。
- 标签切换与拖动保留页面的筛选和滚动状态。
- 在导航栏或命令面板打开「动态关系图」。关系图随活动页面和筛选更新。在平铺浏览中清空作品筛选即可查看全部作品及其关联节点。
- 在 Ctrl/Cmd+P 中打开「作品时间轴」，可拖动标签分屏。焦点切到女演员详情或编辑页时，时间轴显示该演员参与的作品。焦点切到平铺浏览或 DVD 浏览时，时间轴随筛选显示完整结果。操作时间轴时会保留最近关联的页面，点击作品标记可在 DVD 浏览打开作品。
- 联动结果更新时，时间轴会自动缩放到当前作品的发行日期范围。时间轴仅显示有有效发行日期的作品。滚轮以指针为中心缩放，触控板双指滑动、按住左键拖动空白处或中键拖动可平移。
- 「女演员详情（跟随切换）」复用同一个详情标签。「女演员详情（独立页）」可把指定演员单独打开。
- 人物和作品编辑页关闭时支持保存、放弃和取消；应用退出也会先执行关闭检查。

### 浏览、整理和统计

![收藏](../resources/dvd.jpg)

![展开](../resources/dvd2.jpg)

![多作品](../resources/mutiwork.jpg)

- 在「作品展厅」点击刷新更换展示作品，点击封面可在「DVD 浏览」中打开对应作品。在平铺浏览或 DVD 浏览中使用「作品过滤器」调整筛选和排序。
- 从命令面板打开「作品标签管理」「片商管理」或「厂牌管理」维护元数据。「数据质量中心」汇总在库作品完整度，按字段统计封面、人物、发售日、标题、简介、片商等字段的填写比例，并列出疑似重复人物、未归类标签、未关联作品的人物及失效关联。点击某个字段完整度可查看缺少该字段的在库作品并打开作品编辑器定位到对应字段；「未完整信息」可按缺失字段数排序。选择问题后可打开对应的作品、人物或标签编辑器。
- 打开「资料汇总」查看、搜索和导出作品及人物的 CSV。「数据质量中心」提供「采集任务」「批量移入回收站」和「回收站」入口。
- 「统计」「库藏概览」「最喜欢的女优」和「个人记录热力图」可各自打开并停靠。「动态关系图」可点击节点跳转。「暗黑界知识库」可浏览和编辑本地 Markdown 文档。

其他默认快捷键：`W` 添加作品，`M`、`A`、`L` 分别添加自慰、晨勃和性生活记录，`H` 打开在线帮助。

在女演员或男演员列表按 `C`，可保存已加载的人物卡片截图。截图不含筛选栏。在女演员详情页按 `C` 可保存详情卡片截图。

点击导航栏的「在线帮助」会在浏览器打开使用手册。也可以在命令面板选择「在线帮助」或「离线帮助」，离线帮助会在应用内打开随软件打包的文档。

#### DVD 键盘浏览

| 按键 | 书脊浏览 | DVD 展示 |
| --- | --- | --- |
| ← / → | 移动一张书脊 | 查看上一张 / 下一张 |
| ↑ / ↓ | — | 回到上一个 / 前往下一个已打开的作品（盒子打开时） |
| PageUp / PageDown | 移动一屏 | 向前 / 向后跳过一组 |
| Enter | 抽取当前目标 | 打开或关闭盒子 |
| Esc | 取消书脊选中提示 | 将 DVD 放回书架 |
| Home / End | 定位到第一张 / 最后一张书脊 | 展示第一张 / 最后一张 DVD |

在 DVD 场景获得键盘焦点后即可使用这些按键。用键盘移动书架时，目标书脊会略微前移。Enter 抽取书架定位处的 DVD。展示时可以连续切换，每张新 DVD 都以合盖状态显示。每组的步长与书架的一屏宽度对应。
