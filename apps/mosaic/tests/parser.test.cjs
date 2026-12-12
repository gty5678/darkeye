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
    href: url.href, origin: url.origin, pathname: url.pathname,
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
  loadParser(browser, site, {
    window: { location }, location, URL, document: parseHTML(html).document,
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
    location, messages, storage,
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
