const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");
const { parseHTML } = require("linkedom");

function loadParser(browser, site, globals) {
  const extension = path.join(__dirname, "../extensions", browser + "_capture");
  const context = vm.createContext(globals);
  for (const relative of ["work_capture.js", "content/sites/" + site + ".js"]) {
    const filename = path.join(extension, relative);
    vm.runInContext(readFileSync(filename, "utf8"), context, { filename });
  }
}

const fixture = readFileSync(path.join(__dirname, "fixtures/javtxt-detail.html"), "utf8");

for (const browser of ["chrome", "firefox"]) {
  test(browser + " resumes a saved JavTxt navigation and parses the fixture", () => {
    const savedSession = new Map([
      ["darkeye_auto_parse", "true"], ["darkeye_merge_request_id", "request-before-reload"],
      ["id", "TEST-001"]
    ]);
    const sessionStorage = {
      getItem: (key) => savedSession.get(key) ?? null,
      setItem: (key, value) => savedSession.set(key, String(value)),
      removeItem: (key) => savedSession.delete(key)
    };
    const timers = [];
    const messages = [];
    const runtime = {
      onMessage: { addListener() {} },
      sendMessage(message) {
        messages.push(JSON.parse(JSON.stringify(message)));
        return Promise.resolve();
      }
    };
    const { document } = parseHTML(fixture);
    loadParser(browser, "javtxt", {
      window: { location: new URL("https://javtxt.com/v/test-001") }, document,
      chrome: { runtime }, browser: { runtime }, sessionStorage,
      setTimeout: (callback) => timers.push(callback), clearTimeout() {}, console: { log() {} }
    });

    assert.equal(timers.length, 1);
    timers.shift()();
    assert.equal(timers.length, 0);
    assert.deepEqual(messages, [{
      command: "send_crawler_result", web: "javtxt", merge_request_id: "request-before-reload",
      capture_result: { ok: true, status: "Success", requested_id: "TEST-001",
        source_id: "TEST-001", candidates: [], detail: null, data: {
        id: "TEST-001", jp_title: "架空の作品", cn_title: "虚构作品",
        jp_story: "テスト用の説明。", cn_story: "测试用说明。",
        release_date: "2024-02-29", maker: "测试制作方", genre: ["测试分类"],
        series: "", director: "", label: ""
      } }
    }]);
    assert.equal(sessionStorage.getItem("darkeye_auto_parse"), "false");
  });
}

const avbaseFixture = readFileSync(path.join(__dirname, "fixtures/avbase-detail.html"), "utf8");
for (const browser of ["chrome", "firefox"]) {
  test(browser + " extracts AVBase metadata, platform IDs and images", async () => {
    const url = new URL("https://www.avbase.net/works/test:TEST-001");
    const storage = new Map([["darkeye-avbase-cover-task", JSON.stringify({
      requestId: "avbase-fixture", serial: "TEST-001", phase: "detail",
      pathname: url.pathname, deadline: 30_000
    })]]);
    let now = 0;
    const { document } = parseHTML(avbaseFixture);
    const messages = [];
    const runtime = {
      onMessage: { addListener() {} },
      sendMessage(message) {
        messages.push(JSON.parse(JSON.stringify(message)));
        return Promise.resolve();
      }
    };
    loadParser(browser, "avbase", {
      document, location: url, chrome: { runtime }, browser: { runtime },
      sessionStorage: {
        getItem: (key) => storage.get(key) ?? null,
        setItem: (key, value) => storage.set(key, value),
        removeItem: (key) => storage.delete(key)
      },
      Date: { now: () => now },
      setTimeout: (callback, delay) => { now += delay; queueMicrotask(callback); },
      console: { log() {}, warn() {} }
    });
    // Let the parser's asynchronous discovery loop finish with virtual time.
    await new Promise(setImmediate);

    assert.deepEqual(messages, [{
      command: "send_crawler_result", web: "avbase", merge_request_id: "avbase-fixture",
      capture_result: { ok: true, status: "Success", requested_id: "TEST-001",
        source_id: "TEST-001", candidates: [], detail: null, data: {
        fanza_video_ids: ["test00001"], fanza_dvd_ids: [], duga_ids: [], mgs_ids: [],
        release_date: "2024-02-29", maker: "テストメーカー",
        jp_title: "架空の作品", actress_list: ["テスト花子"], tag_list: ["テスト分類"],
        cover_url_list: ["https://example.test/cover.jpg"],
        fanart_url_list: ["https://example.test/still.jpg"]
      } }
    }]);
    assert.equal(storage.has("darkeye-avbase-cover-task"), false);
  });
}

function capturePage(browser, site, url, html, storage = new Map()) {
  const location = {
    href: url.href, origin: url.origin, hostname: url.hostname, pathname: url.pathname,
    assign(href) { this.href = href; }
  };
  const messages = [];
  let receive;
  let now = 0;
  const runtime = {
    onMessage: { addListener(callback) { receive = callback; } },
    sendMessage(message) {
      messages.push(JSON.parse(JSON.stringify(message)));
      return Promise.resolve();
    }
  };
  const document = parseHTML(html).document;
  let tick;
  loadParser(browser, site, {
    window: { location }, location, URL, document,
    setInterval(callback) { tick = callback; return 1; },
    clearInterval() { tick = null; },
    chrome: { runtime }, browser: { runtime },
    sessionStorage: {
      getItem: (key) => storage.get(key) ?? null,
      setItem: (key, value) => storage.set(key, String(value)),
      removeItem: (key) => storage.delete(key)
    },
    Date: { now: () => now },
    setTimeout(callback, delay) { now += delay; queueMicrotask(callback); },
    console: { log() {}, warn() {}, debug() {}, info() {} }
  });
  return {
    location, messages, storage, document,
    tick() { tick?.(); },
    start(serial) {
      receive({ command: site + "-dvdid", serial, mergeRequestId: "test" }, {}, () => {});
    }
  };
}

for (const browser of ["chrome", "firefox"]) {
  const searchUrl = new URL("https://javdb.com/search?q=TEST-001");
  const cards = (...ids) => '<div class="movie-list">' + ids.map((id, index) =>
    `<div class="item"><a class="box" href="/v/${index}"><div class="video-title"><strong>${id}</strong> Title</div></a></div>`
  ).join("") + "</div>";

  test(browser + " JavDB accepts a unique exact result and holds similar or duplicate results", () => {
    for (const [ids, status] of [
      [["TEST-001A", "TEST-001B"], "Ambiguous"],
      [["TEST-001", "TEST-001"], "Ambiguous"],
      [["OTHER-001"], "NotFound"],
      [["TEST-001-V", "TEST-001-Z"], "Ambiguous"],
    ]) {
      const page = capturePage(browser, "javdb", searchUrl, cards(...ids));
      page.start("TEST-001");
      assert.equal(page.location.href, searchUrl.href);
      const result = page.messages[0].capture_result;
      assert.equal(result.status, status);
      assert.equal(result.data, null);
      assert.deepEqual(result.candidates.map(({ id }) => id), status === "Ambiguous" ? ids : []);
    }
    const exact = capturePage(browser, "javdb", searchUrl, cards("TEST-001A", "TEST-001-V", "test-001"));
    exact.start("TEST-001");
    assert.equal(exact.location.href, "https://javdb.com/v/2");
    assert.deepEqual(exact.messages, []);
  });

  test(browser + " JavDB validates resumed detail and preserves unclassified cast", async () => {
    for (const [actual, status] of [
      ["TEST-001-V", "Success"], ["TEST-001A", "InvalidData"], ["", "ParseError"]
    ]) {
      const page = capturePage(browser, "javdb", searchUrl, cards("TEST-001-V"));
      page.start("TEST-001");
      assert.equal(page.location.href, "https://javdb.com/v/0");
      const detail = capturePage(browser, "javdb", new URL(page.location.href), `
        <div class="video-detail"><div class="movie-panel-info">
          <div class="panel-block"><strong>番號:</strong><span class="value">${actual}</span></div>
          <div class="panel-block"><strong>演員:</strong><span class="value">
            <a>Female</a><strong class="symbol female"></strong>
            <a>Male</a><strong class="symbol male"></strong>
            <a>Unknown</a><strong class="symbol"></strong><a>Unmarked</a>
          </span></div>
        </div></div>`, page.storage);
      await new Promise(setImmediate);
      if (!actual) for (let i = 0; i < 8; i++) detail.tick();
      const result = detail.messages[0].capture_result;
      assert.equal(result.status, status);
      if (status === "Success") {
        assert.equal(result.source_id, actual);
        assert.deepEqual(result.data.actress, ["Female"]);
        assert.deepEqual(result.data.actor, ["Male"]);
        assert.deepEqual(result.data.unclassified_cast, ["Unknown", "Unmarked"]);
      } else {
        assert.equal(result.data, null);
      }
    }
  });

  test(browser + " waits for a delayed JavDB detail ID and validates the heading", async () => {
    const search = capturePage(browser, "javdb", searchUrl, cards("TEST-001"));
    search.start("TEST-001");
    const page = capturePage(browser, "javdb", new URL(search.location.href),
      '<div class="video-detail"><h2 class="title is-4"></h2></div>', search.storage);
    await new Promise(setImmediate);
    assert.deepEqual(page.messages, []);
    page.document.querySelector("h2").innerHTML =
      '<strong>TEST-001</strong><strong class="current-title">Example</strong>';
    page.tick();
    assert.equal(page.messages[0].capture_result.data.title, "Example");
  });

  test(browser + " waits for an AVBase search list rendered after load", async () => {
    const page = capturePage(browser, "avbase", new URL("https://www.avbase.net/works?q=TEST-001"),
      "<html><body></body></html>");
    page.start("TEST-001");
    await Promise.resolve();
    page.document.body.innerHTML = '<a href="/works/brand:TEST-001">Test</a>';
    await new Promise(setImmediate);
    assert.equal(page.location.href, "https://www.avbase.net/works/brand:TEST-001");
    assert.deepEqual(page.messages, [{ command: "avbase-ready" }]);
  });

  test(browser + " AVBase distinguishes missing works, parser failures and access challenges", async () => {
    const url = new URL("https://www.avbase.net/works?q=Test-001");
    for (const [html, status] of [
      ['<a href="/works/brand:OTHER-001">Other</a>', "NotFound"],
      ['<a href="/works/%GG">Malformed</a>', "ParseError"],
      ["<p>Unexpected page</p>", "ParseError"],
      ['<div id="challenge-form"></div>', "AccessRequired"],
    ]) {
      const page = capturePage(browser, "avbase", url, "<html><body>" + html + "</body></html>");
      page.start("Test-001");
      await new Promise(setImmediate);
      const result = page.messages.at(-1).capture_result;
      assert.equal(result.status, status);
      assert.equal(result.requested_id, "Test-001");
      assert.equal(result.data, null);
    }
  });
}

for (const browser of ["chrome", "firefox"]) {
  test(browser + " reports Minnano throttling separately from zero matches", () => {
    const location = new URL("https://www.minnano-av.com/search_result.php?search_word=Test");
    const storage = new Map();
    let receive, result;
    const runtime = {
      onMessage: { addListener(fn) { receive = fn; } },
      sendMessage(message) { result = message; }
    };
    loadParser(browser, "minnano-auto", {
      window: { location, addEventListener() {}, DarkEyeMinnanoScrape: {} }, location,
      document: parseHTML("<html><body>検索の間隔が短すぎます。数秒おいて再度お試しください。</body></html>").document,
      chrome: { runtime }, browser: { runtime },
      sessionStorage: {
        getItem: key => storage.get(key),
        setItem: (key, value) => storage.set(key, value),
        removeItem: key => storage.delete(key)
      },
      console: { log() {}, debug() {} }
    });
    receive({ command: "minnano-actress-auto", jpName: "Test", context: { actress_http_request_id: "test" } });
    assert.equal(result.error, "minnano_rate_limited");
    assert.equal(result.context.actress_http_request_id, "test");
    assert.equal(storage.size, 0);
  });
}

for (const browser of ["chrome", "firefox"]) {
  test(browser + " submits the native Minnano form once and preserves only auto tasks", () => {
    for (const manual of [true, false]) {
      const location = new URL("https://www.minnano-av.com/");
      const storage = new Map();
      let receive, onload;
      const runtime = { onMessage: { addListener(fn) { receive = fn; } } };
      const scope = {}, input = {}, button = {value: " Go "};
      const submissions = [];
      const form = {
        method: "get", action: location.origin + "/search_result.php",
        querySelector(selector) {
          if (selector.includes("search_scope")) return scope;
          if (selector.includes("search_word")) return input;
          if (selector.includes("submit")) return button;
        },
        requestSubmit(submitter) { submissions.push(submitter); }
      };
      loadParser(browser, "minnano-auto", {
        window: { location, addEventListener(_, fn) { onload = fn; }, DarkEyeMinnanoScrape: {} }, location,
        document: { title: "", querySelector: selector => selector === "form.form-search" ? form : null },
        chrome: { runtime }, browser: { runtime },
        sessionStorage: {
          getItem: key => storage.get(key),
          setItem: (key, value) => storage.set(key, value),
          removeItem: key => storage.delete(key)
        },
        console: { log() {}, debug() {} }
      });
      receive({ command: manual ? "minnano-manual-search" : "minnano-actress-auto", jpName: "テスト A+B" });
      onload();
      assert.equal(scope.value, "actress");
      assert.equal(input.value, "テスト A+B");
      assert.deepEqual(submissions, [button]);
      assert.equal(storage.has("darkeye_minnano_auto"), !manual);
    }
  });
}

for (const browser of ["chrome", "firefox"]) {
  test(browser + " AV男優まとめ locates START-672 by either ID and separates inline fields", () => {
    const url = new URL("https://avdanyuwiki.com/?s=1start00672");
    for (const id of ["配信品番 ： 1start00672", "メーカー品番 ： START-672"]) {
      const page = capturePage(browser, "avdanyuwiki", url, `<html><body><main>
        <article class="entry-card e-card"><h2>Other</h2>出演男優：Other メーカー品番：START-6720</article>
        <div><h2>Example</h2>出演AV男優 ： <a href="/tag/example/">Example</a>
        <a>Example Title</a>配信開始日 ： 2026/11/24 商品発売日 ： 2026/12/17 収録時間 ： 138分
        出演者 ： <a>Example1</a> 出演男優： Example2 監督 ： Example3 シリーズ ： —- メーカー ： <a>Studio</a>
        レーベル ： <a>Label</a> ジャンル ： 一 二 4K ${id} リンク先削除報告</div>
      </main></body></html>`);
      page.start("START-672");
      assert.equal(page.messages[0].command, "avdanyuwiki-ready");
      const response = page.messages[1];
      assert.equal(response.merge_request_id, "test");
      assert.equal(response.capture_result.status, "Success");
      assert.deepEqual(response.capture_result.data, {
        id: "START-672", director: "Example3", release_date: "2026-11-24",
        actor_list: ["Example2"], actress_list: ["Example1"], cover: "",
        tag_list: ["一", "二", "4K"], maker: "Studio", series: "", label: "Label", runtime: "138"
      });
    }
  });
}

for (const browser of ["chrome", "firefox"]) {
  test(browser + " AVBase waits past navigation links for START-672", async () => {
    const page = capturePage(browser, "avbase", new URL("https://www.avbase.net/works?q=START-672"),
      '<html><body><nav><a href="/works/date">本日発売</a><a href="/works/recent">新着作品</a></nav><main></main></body></html>');
    page.start("START-672");
    await Promise.resolve();
    await Promise.resolve();
    page.document.querySelector("main").innerHTML =
      '<a href="/works/date/2026-11-24">Date</a><a href="/works/sodcreate:START-672">START-672</a>';
    await new Promise(setImmediate);
    assert.equal(page.location.href, "https://www.avbase.net/works/sodcreate:START-672");
    assert.equal(JSON.parse(page.storage.get("darkeye-avbase-cover-task")).phase, "detail");
  });
}

for (const browser of ["chrome", "firefox"]) {
  test(browser + " AVBase deduplicates encoded links but keeps distinct makers ambiguous", async () => {
    const url = new URL("https://www.avbase.net/works?q=START-672");
    const links = '<a href="/works/sodcreate:START-672">Title</a>' +
      '<a href="https://www.avbase.net/works/sodcreate%3ASTART-672/">Cover</a>';
    const page = capturePage(browser, "avbase", url, links);
    page.start("START-672");
    await new Promise(setImmediate);
    assert.equal(page.location.href, "https://www.avbase.net/works/sodcreate%3ASTART-672/");
    const ambiguous = capturePage(browser, "avbase", url, links + '<a href="/works/other:START-672">Other</a>');
    ambiguous.start("START-672");
    await new Promise(setImmediate);
    assert.equal(ambiguous.location.href, url.href);
    assert.equal(ambiguous.messages.at(-1).capture_result.status, "Ambiguous");
  });
}

for (const browser of ["chrome", "firefox"]) {
  const search = new URL("https://javtxt.com/search?type=id&q=MIDA-861");
  const target = '<a class="work" href="/v/561995"><h4 class="work-id">MIDA-861<span class="work-actress">Example</span></h4>已收录</a>';
  test(browser + " JavTxt reports NotFound after following a broken detail link", async () => {
    for (const [path, html] of [
      ["/v/561995", "<body>Not Found</body>"],
      ["/404", "<head><title>404 Not Found</title></head><body><h1>404</h1></body>"],
    ]) {
      const page = capturePage(browser, "javtxt", search, target);
      page.start("MIDA-861");
      assert.equal(page.location.href, "https://javtxt.com/v/561995");
      const detail = capturePage(browser, "javtxt", new URL(path, search), "<html>" + html + "</html>", page.storage);
      await Promise.resolve();
      assert.equal(detail.messages.length, 1);
      assert.equal(detail.messages[0].merge_request_id, "test");
      assert.equal(detail.messages[0].capture_result.status, "NotFound");
      assert.equal(detail.storage.get("darkeye_auto_parse"), "false");
    }
  });

  test(browser + " JavTxt opens MIDA-861 despite adjacent cast or earlier similar results", async () => {
    for (const prefix of ["", '<a class="work" href="/v/1"><h4 class="work-id">MIDA-8610</h4></a>']) {
      const page = capturePage(browser, "javtxt", search, prefix + target);
      page.start("MIDA-861");
      assert.equal(page.location.href, "https://javtxt.com/v/561995");
      const detail = capturePage(browser, "javtxt", new URL(page.location.href),
        fixture.replace("TEST-001", 'MIDA-861 <span class="work-actress">Example</span>'), page.storage);
      await new Promise(setImmediate);
      const response = detail.messages.at(-1);
      assert.equal(response.merge_request_id, "test");
      assert.equal(response.capture_result.source_id, "MIDA-861");
      assert.equal(response.capture_result.status, "Success");
    }
  });
}

for (const browser of ["chrome", "firefox"]) {
  test(browser + " JavTxt waits for the exact card and rejects conflicting detail links", async () => {
    const search = new URL("https://javtxt.com/search?type=id&q=MIDA-861");
    const page = capturePage(browser, "javtxt", search,
      '<html><body><a class="work" href="/v/1">MIDA-8610 Other</a></body></html>');
    page.start("MIDA-861");
    assert.equal(page.location.href, search.href);
    const target = '<a class="work" href="/v/561995">MIDA-861 Example</a>';
    page.document.body.innerHTML += target + target;
    await new Promise(setImmediate);
    assert.equal(page.location.href, "https://javtxt.com/v/561995");
    const conflict = capturePage(browser, "javtxt", search, target + target.replace("561995", "2"));
    conflict.start("MIDA-861");
    assert.equal(conflict.location.href, search.href);
    assert.equal(conflict.messages.at(-1).capture_result.status, "Ambiguous");
  });
}
