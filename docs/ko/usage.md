
## 앱 다운로드 { #_1 }

![앱 다운로드](../resources/下载软件.JPG)

[Releases](https://github.com/gty5678/darkeye/releases)에서 다운로드하세요. 설치판과 포터블 버전 사용 방법은 [Windows](windows-packaging.md) 및 [macOS](macos-packaging.md) 가이드를 참고하세요.

## 브리지와 브라우저 확장 프로그램 설치 { #_2 }

### 브리지 시작 { #_3 }

![](../resources/mosic.jpg)

다운로드한 브리지를 지정하고 자동 시작을 켭니다.

아래는 압축을 푼 확장 프로그램을 로컬에서 불러오는 방법입니다. 스토어 계정은 필요하지 않습니다. 브라우저 세 종류에 모두 설치할 수 있습니다. 페이지가 중복으로 열리지 않도록 자동 수집은 브라우저 하나에서만 켜세요.

배포 패키지에는 압축을 푼 확장 프로그램이 포함되어 있습니다. Windows에서는 `extensions`가 `Darkeye.exe`와 같은 디렉터리에 있습니다. macOS에서는 Finder에서 `Darkeye.app`을 우클릭하고 ‘패키지 내용 보기’를 선택한 뒤 `Contents/MacOS/extensions`를 엽니다.

### Firefox 확장 프로그램 { #firefox }

1. Firefox를 열고 주소창에 `about:debugging#/runtime/this-firefox`를 입력합니다.
2. **임시 부가 기능 로드**(Load Temporary Add-on)를 클릭합니다.
3. 파일 선택 대화 상자에서 `extensions/firefox_capture/manifest.json`을 엽니다.
4. 오른쪽 위에 `DarkEye Capture` 아이콘이 표시되면 로드가 완료된 것입니다.
   - 아이콘이 보이는지 확인합니다.
   - 브라우저를 종료하거나 재시작한 뒤에는 임시 확장 프로그램을 다시 로드합니다.

![](../resources/firefox.JPG)

![](../resources/choosefile_firefox.JPG)

### Chrome 확장 프로그램 { #chrome }

1. Chrome을 열고 주소창에 `chrome://extensions/`를 입력합니다.
2. 오른쪽 위의 **개발자 모드**를 켭니다.
3. **압축해제된 확장 프로그램을 로드합니다**(Load unpacked)를 클릭합니다.
4. 대화 상자에서 `extensions/chrome_capture` 폴더를 선택합니다.
5. 확장 프로그램 목록에서 다음 항목을 확인합니다.
   - `DarkEye Capture`가 표시되고 켜져 있습니다.
   - **세부정보**를 열어 실행 상태를 확인합니다.
     - 백그라운드 페이지 유형은 *Service Worker*입니다.
     - 앱에서 자동 수집 명령을 받는 Offscreen 문서가 실행 중입니다.

![](../resources/chrome.JPG)

![](../resources/choosefile.JPG)

### Edge 확장 프로그램 { #edge }

Edge는 Chromium 기반이므로 `extensions/chrome_capture` 폴더를 그대로 사용할 수 있습니다.

1. Edge를 열고 주소창에 `edge://extensions/`를 입력합니다.
2. 왼쪽 아래의 **개발자 모드**(Developer mode)를 켭니다.
3. **압축 풀린 확장 로드**(Load unpacked)를 클릭합니다.
4. 대화 상자에서 `extensions/chrome_capture` 폴더를 선택합니다.
5. 확장 프로그램 목록에 `DarkEye Capture`가 표시되고 켜져 있는지 확인합니다.

> 자동 수집에 사용할 브라우저를 하나 선택합니다.
> - Firefox를 사용할 경우 Chrome과 Edge에서 `DarkEye Capture`를 끕니다.
> - Chrome이나 Edge를 사용할 경우 Firefox의 부가 기능 관리 화면에서 `DarkEye Capture`를 끕니다.

![](../resources/edge.JPG)

![](../resources/choosefile.JPG)

## 표지 초해상도 서비스 설치 { #cover-upscaling }

[SRkit 안내](https://github.com/gty5678/SRkit)에 따라 모델 가중치를 준비하고 소스에서 서비스를 시작하거나, 사용 중인 플랫폼용으로 빌드한 실행 파일을 사용합니다. DarkEye 설정에서 외부 초해상도 서비스의 URL을 지정합니다. 기본 로컬 주소는 `http://127.0.0.1:8443/v1/upscale`입니다.

## 새 작품 정보 추가 { #_4 }

처음 세 가지는 작품을 추가하는 방법입니다. NFO 파일을 가져올 수도 있습니다. 처음 사용하는 경우 방법 1을 권장합니다.

### 방법 1. 브라우저 확장 프로그램으로 수집하기(권장) { #_5 }

평소 javdb, javlibrary, javtxt 등에서 작품을 찾아보는 경우에 적합합니다.

DarkEye를 시작하고 앞 절의 단계에 따라 Firefox 확장 프로그램을 로드합니다. 다음으로 Firefox에서 지원 사이트를 엽니다. 아래는 javdb를 예로 든 화면입니다.

![](../resources/javdb.JPG)

추가하려는 작품의 상세 페이지를 엽니다.

![](../resources/javdb_detail.JPG)

![브라우저 확장 프로그램 연동 예시](../resources/capture.JPG)

확장 프로그램과 앱이 정상적으로 실행 중이면 작품 페이지에 컬렉션 추가 버튼이 표시됩니다. 버튼을 누르면 작품 정보를 수집해 로컬 데이터베이스에 저장합니다.

수집 중 브라우저에서 javlibrary가 열립니다. Cloudflare 확인 화면이 나타나면 화면의 안내에 따라 직접 확인합니다. 공개일, 감독, 중국어 및 일본어 제목, 줄거리, 출연자, 태그, 표지 등의 정보를 수집합니다.

### 방법 2. 로컬 동영상의 품번 식별하기 { #_6 }

이미 보유한 동영상의 품번을 가능한 한 자동으로 식별해 등록하려는 경우에 적합합니다.

1. DarkEye에서 **설정 → 동영상**을 엽니다.
2. 동영상을 보관한 폴더를 추가합니다. 폴더는 여러 개 선택할 수 있습니다.
3. 경로 목록 아래에서 로컬 동영상을 스캔하고 품번을 추출해 데이터베이스에 등록하는 버튼을 누릅니다.

![](../resources/扫描视频.jpg)

지정한 폴더를 스캔해 파일 이름에서 품번을 추출합니다. 식별한 품번은 수집 대기열에 추가되고, 온라인 정보로 보완됩니다. 요청은 약 20초마다 한 번씩 전송됩니다.

많은 작품을 연속해서 조회하면 사이트의 요청 제한에 도달할 수 있습니다. 파일이 많을 때는 작업을 여러 번으로 나누어 진행합니다.

자동 식별 정확도에는 한계가 있습니다. 작품 목록에서 품번을 마우스 오른쪽 버튼으로 클릭한 뒤 편집 화면에서 주요 정보를 확인하고 수정합니다.

### 방법 3. 품번 직접 추가하기 { #_7 }

품번을 기록하거나 특정 작품을 추가할 때 사용합니다. 앱에서 W 키를 누르면 ‘작품 추가 및 정보 보완’ 창이 열립니다.

![](../resources/add_work.JPG)

표준 품번을 대문자로 입력하고 추가하면 스크래퍼가 작품 정보를 보완합니다.

### 방법 4. NFO 가져오기 { #nfo-import }

#### mdcz nfo 파일을 가져오기 { #mdcz-nfo }

![](../resources/mdcznfo导入.jpg)

이 설정된 인터페이스에서는 이제 동영상 주소로 추가하여 스캐닝 수입을 실행할 수 있습니다.


#### Jvedio / Kodi 형식의 NFO 예시 { #jedio-nfo }

표준 NFO 파일 형식 참조 https://kodi.wiki/view/NFO_files/Templates

예를 들어, nfo의 형태는 다음과 같습니다.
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

이 방법은 입수할 수 있는 방법입니다.

설정의 NFO 페이지에서 Jvedio 가져오기를 선택합니다. [가져오기 방법](#jvedio)을 참조하세요.

#### Jvedio NFO 가져오기 { #jvedio }

Jvedio 또는 Kodi 형식의 `.nfo` 파일을 준비하고 설정에서 ‘Jvedio NFO’를 검색합니다. 단일 파일을 가져오거나, 선택한 폴더를 재귀적으로 읽거나, 설정된 동영상 경로를 스캔할 수 있습니다. 이미 등록된 품번은 건너뜁니다.

### 방법 5. 다른 앱의 데이터베이스에서 가져오기 { #database-import }

다른 오픈 소스 앱의 데이터베이스에서 직접 가져오는 기능이 필요하면 [GitHub Issues](https://github.com/gty5678/darkeye/issues)에 요청할 수 있습니다.

## 이 작품의 정보는 불완전한가요? { #_8 }
예를 들어, 표지판이 없고 제목도 없고, fc2의  ⁇ 도 없습니다. 그 이유는爬虫 사이트에서 해당 정보가 없기 때문입니다.

![](../resources/作品信息不完整.JPG)

아래 4개의 링크를 클릭하여 정보를 확인할 수 있습니다. 이 작품이 없는 설치류를 대표하는 정보원이 없다면, 설치류를 대표하는 문제가 있거나 네트워크 문제가 있다면 왼쪽의 설치류 구역에서 데이터를 보충할 수 있습니다.

![](../resources/外部链接区.JPG)

## 어떻게 빠르게 부족한 정보를 보완할 수 있을까요? { #_9 }

여기서 부족한 정보는 목표 사이트의 정보이지만, 인터넷 문제가 올라가지 않아서 추가할 수 있고, 웹사이트에 없는 것은 수동으로 수정할 수 있습니다.

W 버튼을 누르면 아래의 인터페이스가 나타납니다.

![](../resources/补充缺失信息.jpg)

오른쪽에서 추가해야 할 정보를 선택하고, 배포를 클릭하면 왼쪽에서 정보가 없는 것을 제외하는 것을 권장합니다. 예를 들어 FC2 등이 있습니다.

어떤 필드가 부족한지 판단하고, 그 다음에爬虫爬行이 된 후에 부족한 필드를만 덮는다. 필드 사이의 관계는 또는이다. 예를 들어, 비디오 A는 시간만 부족하며, 비디오 B는 시간만 부족하며, 이 때 시간과 시간표를 선택하면 A와 B를 모두爬虫에 추가하고, 마지막으로 A의 시간만 업데이트하고 B의 시간만 포함되지 않습니다.

만약 원본을 덮고 싶다면 작품 편집 페이지를 클릭하고 이爬虫을 통해 올라갈 수 있습니다.


## 어떻게 작품 정보를 수정할 수 있을까요? { #_10 }

![](../resources/作品页.jpg)

- 클릭 번호를 복사할 수 있습니다

- 왼쪽 버튼을 누르면 점프 문서를 클릭합니다

- 오른쪽 버튼을 누르면 문서를 변경하는 페이지를 점프합니다

![](../resources/作品修改页.jpg)

![편집 화면](../resources/edit.jpg)

1. 표지판  ⁇ 을 클릭하면 현지 사진을 찾을 수 있습니다. 또는javlib의 이미지를 직접 끌어들이면 오른쪽 버튼으로 로컬 사진 위치를 열 수 있습니다.

2. 외부 내비게이션은 다양한 웹사이트를 탐색할 수 있습니다.

3. 크래퍼를 선택하여, 스크래핑 후 이 페이지를 업데이트하고, 업데이트 후에  ⁇ 을 표시하고 변경 사항을 제출할 수 있습니다.

4. 여성 선택기

5. 남성 유로 선택기

6. 기본 정보

7. 자세한 페이지로 이동하면

8. 버튼을 제출

9. 표지 선택기, 왼손잡이는 표지

10. 점프를 클릭하면 연결 지도

11. 편집 영역, 감각을 작성하고, 촬영할 수 있고, `[[ ]]`를 통해 다른 작품에 연결하여 파워디렉션 그래프에서 표시될 수 있습니다.

개조할 수 있는 편집자, 주로 여류구역

![](../resources/爬虫区.JPG)

이爬虫区는 정보를 추가할 수 있으며, 만약 그 정보가 인터넷에 있는 이유는 네트워크 문제가 발생하지 않았기 때문일 뿐이라면, 적절한 것을 선택하고 다운로드를 클릭합니다.


## 어떻게 여성들의 메시지를 수정할 수 있을까요? { #_11 }
당신이 많은 회색 버튼을 볼 때, 당황하지 마십시오. Ctrl/Cmd+P를 누르면 "갱신 표시가 업데이트가 필요한 여성 데이터"를 선택합니다.爬虫은 자동으로 처리되지만,爬虫은 모든 것을 할 수 없습니다. 아래와 같은 이상한 상황을 겪는 것처럼 문제가 발생할 수 있습니다.

![](../resources/女优区.jpg)

![여배우 화면](../resources/actress.jpg)

오른쪽 버튼으로 작업 편집 구역에 들어가

![](../resources/更新女优2.jpg)

아래의 여배우 선택 구역에서 이상한 것을 제거하고 저장합니다.

![](../resources/更新女优3.jpg)

그리고 이 이상한 여성분야로 돌아가서 오른쪽 버튼으로 에디터에 들어가

![](../resources/更新女优4.jpg)

여배우를 제거하기 위해 삭제 버튼을 클릭하세요

![](../resources/更新女优5.jpg)

## 여자들이 거북이거나 회색인가? { #_12 }
설명: 잘못된爬虫, 또는 검색 결과의 많은 경우를 클릭하여 편집

![](../resources/爬虫后灰色女优.jpg)

점프를 클릭

![](../resources/手动选择女优1.jpg)

여배우를 선택하고 클릭하세요

![](../resources/手动选择女优2.jpg)

플러그인을 설치하면 오른쪽 아래에서 수집 버튼을 클릭합니다.

![](../resources/手动选择女优3.jpg)

수집된 정보가 패널에 업데이트되고, 제출을 클릭하면 오른쪽의 중국어는 스스로 천천히 편집해야 합니다. 상위에는 우선 표시가 있습니다.

![](../resources/手动选择女优4.jpg)



## 남배우 프로필 이미지가 회색인가요? { #_13 }
이 방법은 수동으로 정보를 수집하는 것뿐입니다.



## 사용자 정의 외부 링크 { #_14 }
현재 외부 링크는 json를 이용해서

![](../resources/自定义编辑外链1.JPG)


이 json 파일은 `data/crawler_nav_buttons.json`로 열 수 있습니다.

![](../resources/自定义编辑外链2.JPG)

이름과 이름을 포함한 개별 예제, 도약할 url와 설명, 그리고 {serial} 특수한 표지판을 포함하여 이 표지판이 있는 경우 현재 페이지에서 입력된 번호를 꺼내게 됩니다.
```
  {
    "name": "javtxt",
    "url": "https://javtxt.com/search?type=id&q={serial}",
    "description": "获得故事与标题，但是没有封面"
  },
```

다음 예로, 어떤 사이트에서는 fanza에 대한 IPX00247 같은 질문만 받아 `"serial_transform": "fanza",` 라인을 추가합니다.
```
  {
    "name": "fanza",
    "url": "https://www.dmm.co.jp/search/=/searchstr={serial}/limit=30/sort=rankprofile",
    "serial_transform": "fanza",
    "description": "fanza售卖网站，非日本本土，需日本vpn且特殊插件才能访问"
  },
```

이 예제를 추가해 더 나은 지도를 배치할 수 있도록 강력히 추천합니다.
```
  {
    "name": "fanza大图封面",
    "url": "https://awsimgsrc.dmm.co.jp/pics_dig/digital/video/{serial}/{serial}pl.jpg",
    "serial_transform": "fanza",
    "description": "fanza大图封面可能链接"
  },
```


## LLM 번역 사용 { #llm }

LLM 번역을 켜면 수집한 중국어 제목과 줄거리 대신 일본어 제목과 줄거리를 바탕으로 중국어 번역을 생성합니다. 번역에 실패한 항목은 비워 두며, 나중에 다시 번역할 수 있습니다.

### 외부 API 사용 { #api }

OpenAI 호환 번역 API를 설정할 수 있습니다.

### 로컬에서 실행(권장) { #_15 }

아래는 VRAM 8 GB RTX 5060을 기준으로 한 예입니다. llama.cpp 또는 Ollama를 사용할 수 있습니다. GPU를 사용하려면 환경에 맞는 CUDA 또는 Vulkan 빌드를 선택하세요. GPU가 없으면 CPU 빌드를 사용합니다.

- [llama.cpp 릴리스](https://github.com/ggml-org/llama.cpp/releases)
- [Sakura 7B GGUF](https://huggingface.co/SakuraLLM/Sakura-7B-Qwen2.5-v1.0-GGUF/tree/main)
- [Sakura 14B GGUF](https://huggingface.co/SakuraLLM/Sakura-14B-Qwen3-v1.5-GGUF)

Q4 양자화 버전 등 하드웨어에서 실행할 수 있는 GGUF 모델을 받습니다.

#### llama.cpp { #llamacpp }

DarkEye에서 **설정 → 외부 번역 서비스**를 열고 **llama.cpp 실행 도우미**로 이동합니다.

1. llama.cpp Releases를 열고 사용하는 플랫폼용 `llama-server.exe`를 내려받습니다.
2. `llama-server.exe`와 GGUF 모델의 경로를 입력합니다.
3. 모드와 프리셋을 선택합니다. 자동 모드 또는 8 GB GPU 프리셋부터 시도하세요.
4. llama-server를 시작합니다.
5. `/v1/models`를 테스트합니다. 연결이 성공하면 번역 설정이 자동으로 채워집니다.
6. 번역을 테스트하고 결과를 확인합니다.

문제가 있으면 다음 항목을 확인하세요.

- VRAM이 부족하면 `gpu-layers`를 낮추거나 저용량 VRAM 또는 CPU 프리셋을 선택합니다.
- 포트가 사용 중이면 `port`를 바꾸거나 해당 프로세스를 종료합니다.
- 로컬 서버에 인증을 설정하지 않았다면 `API Key`에는 `local`처럼 임의의 값을 입력합니다.

직접 시작하려면 PowerShell에서 `llama-server.exe`가 있는 폴더를 열고, 모델 경로를 자신의 환경에 맞게 수정한 다음 실행합니다.

```
llama-server.exe --host 0.0.0.0 --port 8080 --model E:\LLM\sakura-7b-qwen2.5-v1.0-iq4xs.gguf -c 2048  -n 512 --gpu-layers 99 --batch-size 512 --ubatch-size 256 --threads 6 --cache-type-k q8_0  --cache-type-v q8_0  --no-mmap --mlock --flash-attn 'on'
```

Base URL은 다음 값으로 설정합니다.

```
http://127.0.0.1:8080/v1
```

모델 이름은 보통 로컬 GGUF 파일 이름입니다. `http://127.0.0.1:8080/v1/models`를 열어 확인해도 됩니다.

![](../resources/LLM设置.jpg)

Ctrl/Cmd+P로 번역을 검색한 뒤 누락된 중국어 제목과 줄거리를 채우거나 기존 중국어 번역을 덮어쓰는 옵션을 선택합니다.

## 데이터 백업 { #_16 }

백업, 복원, 이전 및 WebDAV 사용법은 [백업 및 복원](security.md#backup-restore)을 참조하세요.

### WebDAV 백업 { #webdav-windows }

[설정 및 복원 절차](security.md#webdav-backup)를 참조하세요.

## 작업 공간 { #workspace }

Windows에서는 Ctrl, macOS에서는 Cmd를 사용합니다. Ctrl/Cmd+O로 검색, Ctrl/Cmd+P로 명령 팔레트, `Ctrl+,` 또는 `Cmd+,`로 설정을 엽니다. 설정의 단축키 페이지에서 키를 변경할 수 있습니다.

- "세팅"→ "나비게이션  ⁇ "에서 왼쪽의 나비게이션  ⁇ 을 표시하는 입구를 선택할 수도 있고, 전체 내비게이션  ⁇ 을 닫을 수도 있다. 각 입구가 기본적으로 표시되고 변경이 즉시 시행되고 자동으로 저장된다.
- "제정"→ "변단"에서 좌측변단의 열/인수 버튼을 각각 설정할 수 있고, 초점이 떠나면 자동인수되는지 설정할 수 있다. 기존의 자동인수 설정은 양쪽의 초기 값으로 사용된다.
- Ctrl/Cmd+O는 이름, 다른 이름, 번호 또는 제목으로 검색을 지원하며, 또한 레이블, 상사, 제조업자, 시리즈 및 감독을 찾을 수 있습니다. 남우주체, 상사, 제조업자, 시리즈 또는 감독을 선택할 때 DVD를 열고 그에 맞는  ⁇ 표를 적용하십시오.
- Ctrl/Cmd+P를 입력하지 않고 사용 가능한 모든 페이지와 명령어를 탐색할 수 있습니다. "평방 탐색", " 통계" 또는 "표지 관리" 등의 이름을 입력하면 직접 스크린을 할 수 있습니다. 또한 "점" ("도시") "신고" ("soft delet") 와 같은 오래된 이름을 사용하여 새로운 입구를 찾을 수 있습니다.
- "배치"를 입력하면 유지보수 명령을 찾을 수 있습니다. 명령어를 선택하여 현재 작업장에서 실행하고, 명령 패널을 다시 열면 작업 상태를 확인할 수 있습니다.
- 명령어 패널에서 "회복 전제 작업 영역 배열"을 검색하면 "전제" 또는 "순수한 탐색"을 선택할 수 있다. 기본 배열의 중앙에는 DVD 탐색, 평판 탐색, 여배우와 남자 배우가 공유하는 라벨 그룹이 있으며 아래는 작품 시간표이다. 순수한 탐색의 중간에는 DVD 탐색만 있고 왼쪽에는 작품 필터, 오른쪽에는 동적 관계 차트, 아래는 변경된 여배우들의 세부 사항이다. 전환 시는 설정 이외의 레이블을 닫아, 저장되지 않은 편집자가 저장, 포기하거나 삭제할 수 있습니다.
- 방향 키의 선택 결과, Enter 확인, Escape 또는 포커스가 방탄 창을 떠나면 종료됩니다.
- 작품의 세부사항은 DVD 브라우저에서 위치하고 펼쳐진다. 작품의 세부사항에서 시나리오를 열 때, 표지 제목은 "번호·시나리오"로 표시된다.
- 명령어 패널에서 "작품 필터" 탭 페이지를 열고 조건 및 순서를 동시에 스크린하여 평면 브라우저와 DVD 브라우저에 적용하십시오.
- 라벨을 컨텐츠 영역의 가장자리 화면에 끌고 다른 라벨 그룹에 융합하는 데; 오른쪽 라벨은 대량 종료 및 이동 동작을 제공합니다.
- `X` 또는 Ctrl/Cmd+W로 현재 탭을 닫습니다. 텍스트 입력란에서는 `X`를 문자로 입력할 수 있습니다.
- 기본적으로 `gt` / `gT`는 현재 창의 다음 / 이전 탭으로, `gw` / `gW`는 배치 순서에 따라 다음 / 이전 창으로 순환 이동합니다. `gb`는 직전에 활성화된 탭으로 돌아가며 다른 창으로도 이동할 수 있습니다. `g`를 누른 뒤 1.5초 이내에 두 번째 키를 누릅니다. 입력란과 편집기에서는 이 키를 문자로 입력할 수 있습니다. ‘설정 → 단축키’에서 키를 변경하거나 기본값으로 복원할 수 있습니다.
- DVD 보기, 타일 보기, 남배우 및 여배우 페이지에서 `j`는 아래로, `k`는 위로 스크롤합니다. 길게 누르면 연속으로 스크롤합니다. DVD 선반은 마우스 휠과 같은 방향으로 이동합니다. 두 키는 ‘설정 → 단축키’에서 변경할 수 있습니다.
- `workspace-v2.json`를 시작 시 설정 카테고리에서 설정, 레이블 순서 및 활동 페이지를 복원합니다. 파일이 없는 경우 또는 형식이 지원되지 않는 경우 기본 작업 영역을 열습니다. 출력 시 현재 레이저를 저장합니다. 마지막 태그를 닫은 후 빈 작업 영역이 두 개의 단축키를 표시합니다.
- 레이블 관리, 화상관리, 공장 표 관리, 시리즈 관리, 데이터 집약, 개인 기록, 대량 전송 재활용역 및 재활용역은 Ctrl/Cmd+P를 통해 열 수 있습니다.
- 탭 전환 및 드래그 보존 페이지의 스크린 및 스롤 상태
- 나비게이션 상자 또는 명령어 패널에서 "동적 관계 차트"를 열기. 관계 차트는 활동 페이지와 업데이트를 선택합니다. 평면 브라우저에서 빈 작품을 클릭하면 모든 작품과 관련 노트를 볼 수 있습니다.
- Ctrl/Cmd+P에서 "작품 시간축"을 열고, 라벨 분열 화면을 끌 수 있다. 여배우들의 세부사항이나 편집 페이지로 초점을 맞추면, 그 배우가 참여한 작품이 표시된다. 평판 브라우저 또는 DVD를 탐색할 때 집중력축이 전체 결과를  ⁇ 니다. 작업 시간축은 가장 최근에 연관된 페이지를 유지하며, 클릭한 작품 표기에는 DVD를 탐색하여 작품을 열 수 있습니다.
- "배우들의 세부 사항" (→  ⁇ 속 변경) " 같은 세부사항을 반복해서 표시하여 "배우들의 세부사항" (→ 독립 페이지) "를 사용하여 지정된 배우들을 개별적으로 열 수 있습니다.
- 인체 및 작품 편집 페이지가 종료될 때 저장, 포기 및 삭제를 지원합니다. 응용 프로그램 종료도 먼저 종료 검사를 수행합니다.

### 탐색, 정리 및 통계

![DVD 컬렉션](../resources/dvd.jpg)

![DVD 케이스 펼치기](../resources/dvd2.jpg)

![여러 작품을 보는 화면](../resources/mutiwork.jpg)

![분석 차트](../resources/chart.jpg)

- 작품 전시 페이지를 새로 고쳐 표시 작품을 바꾸고, 표지를 클릭해 DVD 보기에서 작품을 엽니다. 타일 보기와 DVD 보기에는 같은 작품 필터와 정렬이 적용됩니다.
- 명령 팔레트에서 태그, 제작사, 레이블을 관리합니다. 데이터 목록에서 작품과 인물을 검색하고 CSV로 내보낼 수 있습니다. 작품을 한꺼번에 휴지통으로 이동한 다음, 휴지통에서 복원하거나 완전히 삭제할 수 있습니다.
- 통계, 소장 자료 개요, 즐겨찾는 여배우, 개인 기록 히트맵을 각각 열고 도킹할 수 있습니다. 관계 그래프의 노드를 클릭하면 해당 항목으로 이동합니다. 지식 베이스에서는 로컬 Markdown을 열고 편집할 수 있습니다.

그 밖의 기본 단축키는 작품 추가 `W`, 부분 스크린샷 `C`, 기본 창 스크린샷 `Shift+C`, 개인 기록 추가 `M`(자위), `A`(아침 발기), `L`(성관계), 온라인 도움말 `H`입니다.

탐색 모음에서 ‘온라인 도움말’을 누르면 브라우저에서 사용 설명서가 열립니다. 명령 팔레트에서는 ‘온라인 도움말’ 또는 ‘오프라인 도움말’을 선택할 수 있습니다. ‘오프라인 도움말’은 앱에 포함된 문서를 앱 안에서 엽니다.
