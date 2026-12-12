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
