const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");
const { parseHTML } = require("linkedom");

const fixture = readFileSync(path.join(__dirname, "fixtures/javtxt-detail.html"), "utf8");

for (const browser of ["chrome", "firefox"]) {
  test(browser + " resumes a saved JavTxt navigation and parses the fixture", () => {
    const script = path.join(__dirname, "../extensions", browser + "_capture/content/sites/javtxt.js");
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
    vm.runInNewContext(readFileSync(script, "utf8"), {
      window: { location: new URL("https://javtxt.com/v/test-001") }, document,
      chrome: { runtime }, browser: { runtime }, sessionStorage,
      setTimeout: (callback) => timers.push(callback), clearTimeout() {}, console: { log() {} }
    }, { filename: script });

    assert.equal(timers.length, 1);
    timers.shift()();
    assert.equal(timers.length, 0);
    assert.deepEqual(messages, [{
      command: "send_crawler_result", id: "TEST-001", web: "javtxt", result: true,
      merge_request_id: "request-before-reload",
      data: {
        id: "TEST-001", jp_title: "架空の作品", cn_title: "虚构作品",
        jp_story: "テスト用の説明。", cn_story: "测试用说明。",
        release_date: "2024-02-29", maker: "测试制作方", genre: ["测试分类"],
        series: "", director: "", label: ""
      }
    }]);
    assert.equal(sessionStorage.getItem("darkeye_auto_parse"), "false");
  });
}

const avbaseFixture = readFileSync(path.join(__dirname, "fixtures/avbase-detail.html"), "utf8");
for (const browser of ["chrome", "firefox"]) {
  test(browser + " extracts AVBase metadata, platform IDs and images", async () => {
    const script = path.join(__dirname, "../extensions", browser + "_capture/content/sites/avbase.js");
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
    vm.runInNewContext(readFileSync(script, "utf8"), {
      document, location: url, chrome: { runtime }, browser: { runtime },
      sessionStorage: {
        getItem: (key) => storage.get(key) ?? null,
        setItem: (key, value) => storage.set(key, value),
        removeItem: (key) => storage.delete(key)
      },
      Date: { now: () => now },
      setTimeout: (callback, delay) => { now += delay; queueMicrotask(callback); },
      console: { log() {}, warn() {} }
    }, { filename: script });
    // Let the parser's asynchronous discovery loop finish with virtual time.
    await new Promise(setImmediate);

    assert.deepEqual(messages, [{
      command: "send_crawler_result", web: "avbase", merge_request_id: "avbase-fixture",
      data: {
        fanza_video_ids: ["test00001"], fanza_dvd_ids: [], duga_ids: [], mgs_ids: [],
        release_date: "2024-02-29", maker: "テストメーカー",
        jp_title: "架空の作品", actress_list: ["テスト花子"], tag_list: ["テスト分類"],
        cover_url_list: ["https://example.test/cover.jpg"],
        fanart_url_list: ["https://example.test/still.jpg"]
      }
    }]);
    assert.equal(storage.has("darkeye-avbase-cover-task"), false);
  });
}
