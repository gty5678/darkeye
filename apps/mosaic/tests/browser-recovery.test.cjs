const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");

for (const [browser, entry] of [["chrome", "offscreen.js"], ["firefox", "background.js"]]) {
  const filename = path.join(__dirname, "../extensions", browser + "_capture", entry);
  const script = readFileSync(filename, "utf8");

  test(browser + " reconnects after bridge loss and handles commands after a fresh startup", () => {
    const connections = [];
    const deliveries = [];
    const timers = [];

    function startBrowser() {
      const event = { addListener() {} };
      vm.runInNewContext(script, {
        EventSource: class {
          constructor(url) {
            this.url = url;
            connections.push(this);
          }
          close() { this.closed = true; }
        },
        setTimeout(callback, delay) { timers.push({ callback, delay }); },
        console: { log() {}, error() {} },
        chrome: { runtime: { sendMessage: ({ payload }) => deliveries.push(payload.url) } },
        browser: {
          runtime: { onMessage: event }, webNavigation: { onErrorOccurred: event },
          windows: { onRemoved: event },
          tabs: {
            onUpdated: event, onRemoved: event,
            create: ({ url }) => {
              deliveries.push(url);
              return Promise.resolve({ id: 1 });
            }
          }
        }
      }, { filename });
    }

    startBrowser();
    assert.equal(connections[0].url, "http://localhost:56790/events");
    connections[0].onerror(new Error("simulated bridge shutdown"));
    assert.equal(connections[0].closed, true);
    assert.equal(timers.length, 1);
    const { callback, delay } = timers.shift();
    assert.equal(delay, 5000);
    callback();
    assert.equal(connections.length, 2);

    const send = (connection, slug) => connection.onmessage({
      data: JSON.stringify({ type: "navigate", url: "https://example.test/" + slug })
    });
    send(connections[1], "reconnected");
    connections[1].close();
    startBrowser();
    assert.equal(connections.length, 3);
    send(connections[2], "fresh-start");
    assert.deepEqual(deliveries, [
      "https://example.test/reconnected", "https://example.test/fresh-start"
    ]);
  });
}

for (const name of ["chrome", "firefox"]) {
  function launchHarness({ tabs = [], createError, startError } = {}) {
    const dir = path.join(__dirname, "../extensions", name + "_capture");
    const timers = new Map();
    const posts = [];
    let now = 0;
    let id = 100;
    let timerId = 0;
    let creates = 0;
    let sends = 0;
    const sent = [];
    function event() {
      let listener;
      return { addListener(fn) { listener = fn; }, emit(...args) { return listener?.(...args); } };
    }
    const windows = {
      onRemoved: event(),
      async getAll() { return []; },
      async create() {
        if (startError) throw new Error(startError);
        return { id: 1 };
      },
    };
    const api = {
      windows,
      tabs: {
        onRemoved: event(), onUpdated: event(),
        async query() { return tabs.slice(); },
        async get(tabId) { return tabs.find(t => t.id === tabId); },
        async create() {
          creates++;
          if (createError) throw new Error(createError);
          const tab = { id: id++, windowId: 1, url: "about:blank" };
          tabs.push(tab);
          return tab;
        },
        async update(tabId, { url }) {
          tabs.find((tab) => tab.id === tabId).url = url;
        },
        async reload() {},
        async remove(tabId) {
          const index = tabs.findIndex((tab) => tab.id === tabId);
          if (index >= 0) tabs.splice(index, 1);
          api.tabs.onRemoved.emit(tabId);
        },
        async sendMessage(id, message) { sends++; sent.push(message); },
      },
      runtime: {
        getURL(file) { return "https://extension.test/" + file; },
        onMessage: event(), onStartup: event(), onInstalled: event(),
      },
      storage: { session: { async get() { return {}; }, async remove() {}, async set() {} } },
      webNavigation: { onErrorOccurred: event() },
      offscreen: { async hasDocument() { return true; } },
    };
    const context = vm.createContext({
      chrome: api, browser: api, URL,
      EventSource: class {},
      importScripts() {},
      Date: { now: () => now },
      console: { log() {}, error() {}, warn() {} },
      setTimeout(fn, ms) { timers.set(++timerId, { fn, at: now + ms }); return timerId; },
      clearTimeout(key) { timers.delete(key); },
      async fetch(url, options) {
        posts.push({ url, body: JSON.parse(options.body) });
        return { ok: true, async json() { return {}; } };
      },
      convertFanzaForAvdanyuwiki: (value) => value,
    });
    for (const filename of ["work_capture.js", "background.js"])
      vm.runInContext(readFileSync(path.join(dir, filename), "utf8"), context, { filename });
    const flush = () => new Promise(setImmediate);
    async function advance(ms) {
      const target = now + ms;
      await flush();
      for (;;) {
        const next = [...timers].sort((a, b) => a[1].at - b[1].at)[0];
        if (!next || next[1].at > target) break;
        timers.delete(next[0]);
        now = next[1].at;
        next[1].fn();
        await flush();
      }
      now = target;
    }
    return {
      minnano: (id, mid = "") => context.startMinnanoActressHttpFetch(id, "Test", mid),
      navigate: url => context.handleCommand({type: "navigate", url, context: {actress_id: "1"}}), sent,
      warnings: () => posts.filter(({ url }) => url.endsWith("/crawler-backlog-warning")),
      api, tabs, advance, creates: () => creates, sends: () => sends,
      start: (requestId, serial = "123") => context.startWorkMergeFetch(requestId, serial),
      result: (rid) => posts.find(({ body }) => body.request_id === rid)?.body,
    };
  }

  for (const site of ["avdanyuwiki", "avbase", "javtxt"]) {
    test(name + " starts " + site + " before image load and sends only once", async () => {
      const h = launchHarness();
      h.start("early", "START-672");
      await h.advance(0);
      const tab = h.tabs.find(t => t.url.includes(site + "."));
      assert.ok(tab);
      h.api.runtime.onMessage.emit({command: site + "-ready"}, {tab}, () => {});
      assert.equal(h.sent[0].command, site + "-dvdid");
      h.api.tabs.onUpdated.emit(tab.id, {status: "complete"}, tab);
      await h.advance(0);
      assert.equal(h.sends(), 1);
    });
  }

  test(name + " routes editor searches through the homepage without auto-capture", async () => {
    const h = launchHarness();
    h.navigate("https://www.minnano-av.com/search_result.php?search_scope=actress&search_word=A%2BB+Test");
    await h.advance(0);
    const tab = h.tabs[0];
    assert.equal(tab.url, "https://www.minnano-av.com/");
    for (let i = 0; i < 2; i++) h.api.tabs.onUpdated.emit(tab.id, { status: "complete" }, tab);
    assert.equal(h.sent.length, 1);
    assert.equal(h.sent[0].command, "minnano-manual-search");
    assert.equal(h.sent[0].jpName, "A+B Test");
  });

  test(name + " spaces Minnano searches without delaying direct details or work tabs", async () => {
    const h = launchHarness();
    h.minnano("first");
    h.minnano("second");
    h.minnano("direct", "123");
    h.start("work");
    await h.advance(7999);
    assert.equal(h.tabs.filter(t => t.url === "https://www.minnano-av.com/").length, 1);
    assert.ok(h.tabs.some(t => t.url.endsWith("actress123.html")));
    assert.ok(h.tabs.some(t => t.url.includes("avbase.net")));
    await h.advance(1);
    assert.equal(h.tabs.filter(t => t.url === "https://www.minnano-av.com/").length, 2);
  });

  test(name + " retries a limited Minnano search in place only once", async () => {
    const h = launchHarness();
    h.minnano("rate");
    await h.advance(0);
    const tab = h.tabs[0];
    const results = "https://www.minnano-av.com/search_result.php?search_word=Test";
    const limit = () => h.api.runtime.onMessage.emit({
      command: "capture_minnano_actress", error: "minnano_rate_limited",
      context: { actress_http_request_id: "rate" }
    }, { tab }, () => {});
    h.api.tabs.onUpdated.emit(tab.id, { status: "complete" }, tab);
    await h.advance(0);
    tab.url = results;
    limit();
    await h.advance(14999);
    assert.equal(tab.url, results);
    await h.advance(1);
    assert.equal(tab.url, "https://www.minnano-av.com/");
    h.api.tabs.onUpdated.emit(tab.id, { status: "complete" }, tab);
    await h.advance(0);
    assert.equal(h.sends(), 2);
    tab.url = results;
    limit();
    await h.advance(16000);
    assert.equal(tab.url, results);
    assert.match(h.result("rate").error, /搜索间隔过短/);
    await h.advance(5000);
    assert.equal(h.tabs.length, 0);
  });

  test(name + " bounds temporary failures and stops creating tabs after a breaker opens", async () => {
    const h = launchHarness({ createError: "Temporary IPC error" });
    h.start("first");
    await h.advance(2000);
    assert.equal(h.creates(), 3);
    assert.match(h.result("first").error, /crawler_circuit_open/);
    h.start("second");
    await h.advance(2000);
    assert.equal(h.creates(), 3);
    assert.match(h.result("second").error, /crawler_circuit_open/);
  });

  test(name + " reports navigation errors and closes abandoned Minnano tabs", async () => {
    const h = launchHarness();
    h.minnano("direct", "123");
    await h.advance(0);
    const tab = h.tabs.find((item) => item.url.endsWith("actress123.html"));
    assert.ok(tab);
    for (let attempt = 0; attempt < 3; ++attempt) {
      h.api.webNavigation.onErrorOccurred.emit({
        tabId: tab.id, frameId: 0, error: "NS_ERROR_NET_RESET", url: tab.url
      });
      await h.advance(2000);
    }
    assert.match(h.result("direct").error, /max-auto-reload:2/);
    assert.match(h.result("direct").error, /NS_ERROR_NET_RESET/);
    await h.advance(5000);
    assert.equal(h.tabs.includes(tab), false);
  });

  test(name + " force-closes completed Minnano tabs even if the page navigates", async () => {
    const h = launchHarness();
    h.minnano("done", "123");
    await h.advance(0);
    const tab = h.tabs.find((item) => item.url.endsWith("actress123.html"));
    assert.ok(tab);
    h.api.runtime.onMessage.emit({
      command: "capture_minnano_actress",
      data: { "日文名": "Test" },
      context: { actress_http_request_id: "done" }
    }, { tab }, () => {});
    await h.advance(4999);
    assert.ok(h.tabs.includes(tab));
    h.api.tabs.onUpdated.emit(tab.id, { status: "loading" }, tab);
    await h.advance(1);
    assert.equal(h.tabs.includes(tab), false);
  });

  for (const [status, destination, shouldClose] of [
    ["Success", "https://www.javlibrary.com/cn/?v=test", true],
    ["Success", "https://example.org/", false],
    ["ParseError", "https://www.javlibrary.com/cn/?v=test", false],
  ]) {
    test(name + " JavLibrary " + status + " followed by navigation to " + destination, async () => {
      const h = launchHarness();
      h.start("work", "ABC-123");
      await h.advance(0);
      const tab = h.tabs.find(t => t.url.includes("javlibrary.com"));
      assert.ok(tab);
      h.api.tabs.onUpdated.emit(tab.id, { status: "complete" }, tab);
      h.api.runtime.onMessage.emit({
        command: "send_crawler_result", merge_request_id: "work", web: "javlib",
        capture_result: { status, source_id: "ABC-123", data: { title: "Test" } }
      }, { tab }, () => {});
      await h.advance(1000);
      h.api.tabs.onUpdated.emit(tab.id, { status: "loading" }, tab);
      h.api.tabs.onUpdated.emit(tab.id, { url: destination }, tab);
      await h.advance(3999);
      assert.ok(h.tabs.includes(tab));
      await h.advance(1);
      assert.equal(h.tabs.includes(tab), !shouldClose);
    });
  }

  for (const status of ["NotFound", "ParseError", "Timeout"]) {
    test(name + " closes failed AVDanyuWiki tab after " + status, async () => {
      const h = launchHarness();
      h.start("work", "ABC-123");
      await h.advance(0);
      const tab = h.tabs.find(t => t.url.includes("avdanyuwiki.com"));
      assert.ok(tab);
      if (status === "Timeout") {
        await h.advance(30000);
      } else {
        h.api.runtime.onMessage.emit({
          command: "send_crawler_result", merge_request_id: "work", web: "avdanyuwiki",
          capture_result: { status }
        }, { tab }, () => {});
      }
      h.api.tabs.onUpdated.emit(tab.id, { status: "loading" }, tab);
      await h.advance(4999);
      assert.ok(h.tabs.includes(tab));
      await h.advance(1);
      assert.ok(!h.tabs.includes(tab));
      await h.advance(30000);
      assert.equal(h.result("work").per_site.avdanyuwiki.status, status);
    });
  }

  for (const status of ["NotFound", "ParseError"]) {
    test(name + " closes JavTxt only for NotFound among failures: " + status, async () => {
      const h = launchHarness();
      h.start("work", "ABC-123");
      await h.advance(0);
      const tab = h.tabs.find(t => t.url.includes("javtxt.com"));
      assert.ok(tab);
      h.api.runtime.onMessage.emit({
        command: "send_crawler_result", merge_request_id: "work", web: "javtxt",
        capture_result: { status }
      }, { tab }, () => {});
      h.api.tabs.onUpdated.emit(tab.id, { url: "https://javtxt.com/404" }, tab);
      await h.advance(4999);
      assert.ok(h.tabs.includes(tab));
      await h.advance(1);
      assert.equal(h.tabs.includes(tab), status !== "NotFound");
      await h.advance(30000);
      assert.equal(h.result("work").per_site.javtxt.status, status);
    });
  }

  test(name + " keeps timed-out work tabs for inspection", async () => {
    const h = launchHarness();
    h.start("first");
    await h.advance(100);
    const javdb = h.tabs.find((tab) => tab.url.includes("javdb.com"));
    assert.ok(javdb);
    h.api.tabs.onUpdated.emit(javdb.id, { status: "complete" }, javdb);
    assert.equal(h.sends(), 1);
    await h.advance(40000);
    assert.match(h.result("first").per_site.avbase.detail, /page_load/);
    assert.match(h.result("first").per_site.javdb.detail, /parse/);
    assert.equal(h.tabs.length, 2);
  });

  test(name + " closes only successful tabs five seconds after capture", async () => {
    const h = launchHarness();
    h.start("work");
    await h.advance(3000);
    const [javdb, avbase] = h.tabs;
    h.api.webNavigation.onErrorOccurred.emit({
      tabId: javdb.id, frameId: 0, error: "NS_BINDING_ABORTED", url: javdb.url
    });
    await h.advance(1000);
    for (const [tab, web, status] of [[javdb, "javdb", "Success"], [avbase, "avbase", "ParseError"]]) {
      h.api.tabs.onUpdated.emit(tab.id, { status: "complete" }, tab);
      h.api.runtime.onMessage.emit({
        command: "send_crawler_result", merge_request_id: "work", web,
        capture_result: { status, data: { title: "Test" } }
      }, { tab }, () => {});
    }
    assert.equal(h.sends(), 2);
    assert.equal(h.result("work").per_site.javdb.status, "Success");
    await h.advance(4999);
    assert.equal(h.tabs.length, 2);
    await h.advance(1);
    assert.deepEqual(h.tabs, [avbase]);
  });

  test(name + " cancels scheduled closing if the tab navigates", async () => {
    const h = launchHarness();
    h.start("work");
    await h.advance(0);
    const tab = h.tabs[0];
    h.api.runtime.onMessage.emit({
      command: "send_crawler_result", merge_request_id: "work", web: "javdb",
      capture_result: { status: "Success", data: { title: "Test" } }
    }, { tab }, () => {});
    await h.advance(4000);
    h.api.tabs.onUpdated.emit(tab.id, { url: "https://example.org/" }, tab);
    await h.advance(2000);
    assert.ok(h.tabs.includes(tab));
  });

  test(name + " opens same-site tasks immediately even with an old AVBase tab", async () => {
    const h = launchHarness({ tabs: [{ id: 1, url: "https://www.avbase.net/works" }] });
    h.start("first");
    h.start("second");
    await h.advance(0);
    assert.equal(h.creates(), 4);
    assert.equal(h.tabs.filter(t => t.url.includes("avbase.net")).length, 3);
    assert.equal(h.warnings().length, 0);
  });

  test(name + " rejects a full window immediately and warns once until below capacity", async () => {
    const tabs = Array.from({ length: 11 }, (_, id) => ({ id, url: "about:blank" }));
    const h = launchHarness({ tabs });
    h.start("partial");
    h.start("full");
    await h.advance(0);
    assert.equal(h.creates(), 1);
    assert.equal(h.tabs.length, 12);
    assert.match(h.result("full").error, /crawler_tab_limit/);
    assert.equal(h.warnings().length, 1);
    assert.equal(h.warnings()[0].body.count, 12);
    assert.equal(h.warnings()[0].body.threshold, 12);
    await h.api.tabs.remove(0);
    await h.advance(500);
    assert.equal(h.creates(), 1);
    h.start("next");
    await h.advance(0);
    assert.equal(h.creates(), 2);
    assert.equal(h.warnings().length, 2);
  });
}
