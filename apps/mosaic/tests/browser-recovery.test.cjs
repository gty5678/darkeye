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
        async remove(tabId) {
          const index = tabs.findIndex((tab) => tab.id === tabId);
          if (index >= 0) tabs.splice(index, 1);
          api.tabs.onRemoved.emit(tabId);
        },
        async sendMessage() { sends++; },
      },
      runtime: {
        getURL(file) { return "https://extension.test/" + file; },
        onMessage: event(), onStartup: event(), onInstalled: event(),
      },
      storage: { session: { async remove() {} } },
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
        return { async json() { return {}; } };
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
      api, tabs, advance, creates: () => creates, sends: () => sends,
      start: (requestId) => context.startWorkMergeFetch(requestId, "123"),
      result: (rid) => posts.find(({ body }) => body.request_id === rid)?.body,
    };
  }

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

  test(name + " reports each timeout phase and closes timed-out tabs", async () => {
    const h = launchHarness();
    h.start("first");
    await h.advance(100);
    const javdb = h.tabs.find((tab) => tab.url.includes("javdb.com"));
    assert.ok(javdb);
    h.api.tabs.onUpdated.emit(javdb.id, { status: "complete" }, javdb);
    assert.equal(h.sends(), 1);
    h.start("queued");
    await h.advance(20000);
    assert.match(h.result("queued").error, /startup/);
    assert.equal(h.creates(), 2);
    assert.equal(h.result("first"), undefined);
    await h.advance(20000);
    assert.match(h.result("first").per_site.avbase.detail, /page_load/);
    assert.match(h.result("first").per_site.javdb.detail, /parse/);
    assert.deepEqual(h.tabs, []);
  });

  test(name + " counts pre-existing tabs toward the dedicated window limit", async () => {
    const tabs = Array.from({ length: 12 }, (_, id) => ({ id, url: "about:blank" }));
    const h = launchHarness({ tabs });
    h.start("full-window");
    await h.advance(20000);
    assert.equal(h.creates(), 0);
    assert.match(h.result("full-window").error, /startup/);
  });
}
