
## 앱 다운로드 { #_1 }

![앱 다운로드](assets/下载软件.JPG)

페이지 아래에 있는 브라우저 확장 프로그램도 함께 다운로드합니다.

## 브리지와 브라우저 확장 프로그램 설치 { #_2 }

### 브리지 시작 { #_3 }

![](assets/mosic.jpg)

다운로드한 브리지를 지정하고 자동 시작을 켭니다.

아래는 압축을 푼 확장 프로그램을 로컬에서 불러오는 방법입니다. 스토어 계정은 필요하지 않습니다. 브라우저 세 종류에 모두 설치할 수 있습니다. 페이지가 중복으로 열리지 않도록 자동 수집은 브라우저 하나에서만 켜세요.

### Firefox 확장 프로그램 { #firefox }

1. Firefox를 열고 주소창에 `about:debugging#/runtime/this-firefox`를 입력합니다.
2. **임시 부가 기능 로드**(Load Temporary Add-on)를 클릭합니다.
3. 파일 선택 대화 상자에서 저장소의 `extensions/firefox_capture/manifest.json`을 선택해 엽니다.
4. 오른쪽 위에 `DarkEye Capture` 아이콘이 표시되면 로드가 완료된 것입니다.
   - 아이콘이 보이는지 확인합니다.
   - 브라우저를 종료하거나 재시작한 뒤에는 임시 확장 프로그램을 다시 로드합니다.

![](assets/firefox.JPG)
![](assets/choosefile_firefox.JPG)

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

![](assets/chrome.JPG)
![](assets/choosefile.JPG)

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

![](assets/edge.JPG)
![](assets/choosefile.JPG)

## 새 작품 정보 추가 { #_4 }

주로 세 가지 방법을 사용합니다. 처음에는 브라우저 확장 프로그램으로 수집하는 방법을 권장합니다.

### 방법 1. 브라우저 확장 프로그램으로 수집하기(권장) { #_5 }

평소 javdb, javlibrary, javtxt 등에서 작품을 찾아보는 경우에 적합합니다.

DarkEye를 시작하고 앞 절의 단계에 따라 Firefox 확장 프로그램을 로드합니다. 다음으로 Firefox에서 지원 사이트를 엽니다. 아래는 javdb를 예로 든 화면입니다.

![](assets/javdb.JPG)

추가하려는 작품의 상세 페이지를 엽니다.

![](assets/javdb_detail.JPG)

확장 프로그램과 앱이 정상적으로 실행 중이면 작품 페이지에 컬렉션 추가 버튼이 표시됩니다. 버튼을 누르면 작품 정보를 수집해 로컬 데이터베이스에 저장합니다.

수집 중 브라우저에서 javlibrary가 열립니다. Cloudflare 확인 화면이 나타나면 화면의 안내에 따라 직접 확인합니다. 공개일, 감독, 중국어 및 일본어 제목, 줄거리, 출연자, 태그, 표지 등의 정보를 수집합니다.

### 방법 2. 로컬 동영상의 품번 식별하기 { #_6 }

이미 보유한 동영상의 품번을 가능한 한 자동으로 식별해 등록하려는 경우에 적합합니다.

1. DarkEye에서 **설정 → 동영상**을 엽니다.
2. 동영상을 보관한 폴더를 추가합니다. 폴더는 여러 개 선택할 수 있습니다.
3. 경로 목록 아래에서 로컬 동영상을 스캔하고 품번을 추출해 데이터베이스에 등록하는 버튼을 누릅니다.

![](assets/扫描视频.jpg)

지정한 폴더를 스캔해 파일 이름에서 품번을 추출합니다. 식별한 품번은 수집 대기열에 추가되고, 온라인 정보로 보완됩니다. 요청은 약 20초마다 한 번씩 전송됩니다.

많은 작품을 연속해서 조회하면 사이트의 요청 제한에 도달할 수 있습니다. 파일이 많을 때는 작업을 여러 번으로 나누어 진행합니다.

자동 식별 정확도에는 한계가 있습니다. 작품 목록에서 품번을 마우스 오른쪽 버튼으로 클릭한 뒤 편집 화면에서 주요 정보를 확인하고 수정합니다.

### 방법 3. 품번 직접 추가하기 { #_7 }

품번을 기록하거나 특정 작품을 추가할 때 사용합니다. 앱에서 W 키를 누르면 ‘작품 추가 및 정보 보완’ 창이 열립니다.

![](assets/add_work.JPG)

표준 품번을 대문자로 입력하고 추가하면 스크래퍼가 작품 정보를 보완합니다.

### mdcz nfo 파일을 가져오기 { #mdcz-nfo }

![](assets/mdcznfo导入.jpg)
이 설정된 인터페이스에서는 이제 동영상 주소로 추가하여 스캐닝 수입을 실행할 수 있습니다.


### Jedio NFO 파일을 가져오기 { #jedio-nfo }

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

설정-> 개별 NFO 데이터를 가져오기



### Jvedio에서 데이터를 전송 { #jvedio }
감사합니다.[4965898](https://github.com/4965898)노인은 스크린을 썼고, Jvedio의 데이터를 NFO로 내보내서 이 소프트웨어를 입력할 수 있는 스크린을 실행했습니다.

https://raw.githubusercontent.com/de4321/darkeye/refs/heads/main/scripts/jvideo2nfo.py

브라우저를 열면 오른쪽 키로 PSY 파일을 저장합니다

또는 창고 위치를 스크립트/jvideo2fno.py에서 다운로드할 수 있습니다.

다음 두 위치에서 변경
![](assets/jvedio2nfo.jpg)

파이썬을 사용하여 스크립트를 실행하여 nfo를 포함하는 냄새 파일이 생성됩니다.

그리고 4번으로 이 소프트웨어를 가져오게 됩니다.


## 이 작품의 정보는 불완전한가요? { #_8 }
예를 들어, 표지판이 없고 제목도 없고, fc2의  ⁇ 도 없습니다. 그 이유는爬虫 사이트에서 해당 정보가 없기 때문입니다.
![](assets/作品信息不完整.JPG)

아래 4개의 링크를 클릭하여 정보를 확인할 수 있습니다. 이 작품이 없는 설치류를 대표하는 정보원이 없다면, 설치류를 대표하는 문제가 있거나 네트워크 문제가 있다면 왼쪽의 설치류 구역에서 데이터를 보충할 수 있습니다.
![](assets/外部链接区.JPG)

## 어떻게 빠르게 부족한 정보를 보완할 수 있을까요? { #_9 }

여기서 부족한 정보는 목표 사이트의 정보이지만, 인터넷 문제가 올라가지 않아서 추가할 수 있고, 웹사이트에 없는 것은 수동으로 수정할 수 있습니다.

W 버튼을 누르면 아래의 인터페이스가 나타납니다.
![](assets/补充缺失信息.jpg)

오른쪽에서 추가해야 할 정보를 선택하고, 배포를 클릭하면 왼쪽에서 정보가 없는 것을 제외하는 것을 권장합니다. 예를 들어 FC2 등이 있습니다.

어떤 필드가 부족한지 판단하고, 그 다음에爬虫爬行이 된 후에 부족한 필드를만 덮는다. 필드 사이의 관계는 또는이다. 예를 들어, 비디오 A는 시간만 부족하며, 비디오 B는 시간만 부족하며, 이 때 시간과 시간표를 선택하면 A와 B를 모두爬虫에 추가하고, 마지막으로 A의 시간만 업데이트하고 B의 시간만 포함되지 않습니다.

만약 원본을 덮고 싶다면 작품 편집 페이지를 클릭하고 이爬虫을 통해 올라갈 수 있습니다.


## 어떻게 작품 정보를 수정할 수 있을까요? { #_10 }

![](assets/作品页.jpg)
- 클릭 번호를 복사할 수 있습니다

- 왼쪽 버튼을 누르면 점프 문서를 클릭합니다

- 오른쪽 버튼을 누르면 문서를 변경하는 페이지를 점프합니다

![](assets/作品修改页.jpg)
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

![](assets/爬虫区.JPG)
이爬虫区는 정보를 추가할 수 있으며, 만약 그 정보가 인터넷에 있는 이유는 네트워크 문제가 발생하지 않았기 때문일 뿐이라면, 적절한 것을 선택하고 다운로드를 클릭합니다.


## 어떻게 여성들의 메시지를 수정할 수 있을까요? { #_11 }
당신이 많은 회색 버튼을 볼 때, 당황하지 마십시오. Ctrl/Cmd+P를 누르면 "갱신 표시가 업데이트가 필요한 여성 데이터"를 선택합니다.爬虫은 자동으로 처리되지만,爬虫은 모든 것을 할 수 없습니다. 아래와 같은 이상한 상황을 겪는 것처럼 문제가 발생할 수 있습니다.
![](assets/女优区.jpg)

오른쪽 버튼으로 작업 편집 구역에 들어가
![](assets/更新女优2.jpg)

아래의 여배우 선택 구역에서 이상한 것을 제거하고 저장합니다.
![](assets/更新女优3.jpg)

그리고 이 이상한 여성분야로 돌아가서 오른쪽 버튼으로 에디터에 들어가
![](assets/更新女优4.jpg)

여배우를 제거하기 위해 삭제 버튼을 클릭하세요
![](assets/更新女优5.jpg)

## 여자들이 거북이거나 회색인가? { #_12 }
설명: 잘못된爬虫, 또는 검색 결과의 많은 경우를 클릭하여 편집
![](assets/爬虫后灰色女优.jpg)

점프를 클릭
![](assets/手动选择女优1.jpg)

여배우를 선택하고 클릭하세요
![](assets/手动选择女优2.jpg)

플러그인을 설치하면 오른쪽 아래에서 수집 버튼을 클릭합니다.
![](assets/手动选择女优3.jpg)

수집된 정보가 패널에 업데이트되고, 제출을 클릭하면 오른쪽의 중국어는 스스로 천천히 편집해야 합니다. 상위에는 우선 표시가 있습니다.
![](assets/手动选择女优4.jpg)



## 남자도 灰? { #_13 }
이 방법은 수동으로 정보를 수집하는 것뿐입니다.



## 사용자 정의 외부 링크 { #_14 }
현재 외부 링크는 json를 이용해서

![](assets/自定义编辑外链1.JPG)


이 json 파일은 `data/crawler_nav_buttons.json`로 열 수 있습니다.
![](assets/自定义编辑外链2.JPG)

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

![](assets/LLM设置.jpg)

Ctrl/Cmd+P로 번역을 검색한 뒤 누락된 중국어 제목과 줄거리를 채우거나 기존 중국어 번역을 덮어쓰는 옵션을 선택합니다.

## 데이터 백업 { #_16 }

전체 데이터 백업과 간소화된 백업을 사용할 수 있습니다.

### WebDAV 클라우드 백업(Windows) { #webdav-windows }

**설정 → 데이터베이스**에서 WebDAV 클라우드 백업을 설정할 수 있습니다.

- `Base URL`, `Remote Root`, `Profile`, 시간 제한(초)을 입력하고 저장합니다.
- 자격 증명 저장 버튼을 누르고 WebDAV 사용자 이름과 암호를 입력합니다.
- 자격 증명은 Windows 자격 증명 관리자에 저장됩니다.
- 연결 테스트로 연결 상태를 확인할 수 있습니다.
- 백업 후 자동 업로드를 켜면 로컬 백업이 생성된 뒤 WebDAV로 업로드합니다.
- 업로드에 실패해도 이미 생성된 로컬 백업은 사용할 수 있습니다.
- 클라우드 백업 목록을 둘러보거나 내려받아 복원할 수 있습니다.
