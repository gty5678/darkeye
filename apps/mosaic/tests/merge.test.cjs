const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");

for (const browser of ["chrome", "firefox"]) {
  const script = path.join(__dirname, "../extensions", browser + "_capture", "merge_work.js");
  const context = vm.createContext({ console: { warn() {} } });
  vm.runInContext(readFileSync(script, "utf8"), context, { filename: script });

  const merge = (sites) => JSON.parse(JSON.stringify(
    context.mergeCrawlResultsNoTranslate(sites, "TEST-001")
  ));

  test(browser + " gives priority to valid sources and falls through empty arrays", () => {
    const input = {
      avbase: {
        jp_title: "優先タイトル", director: " — ", maker: "Primary maker",
        actress_list: [], release_date: "2024/2/29", fanart_url_list: ["a.jpg"]
      },
      avdanyuwiki: {
        director: "Secondary director", maker: "Other maker", release_date: "2024-02-29",
        runtime: 0, actress_list: ["花子"], cover: "https://example.test/cover.jpg"
      },
      javlib: {
        title: "Lower priority", length: "90 min", fanart: [],
        image: "https://example.test/cover.jpg"
      },
      javdb: { actress: [], fanart: [] }
    };
    const original = structuredClone(input);
    const result = merge(input);
    assert.equal(result.serial_number, "TEST-001");
    assert.equal(result.jp_title, "優先タイトル");
    assert.equal(result.director, "Secondary director");
    assert.equal(result.maker, "Primary maker");
    assert.equal(result.release_date, "2024-02-29");
    assert.equal(result.runtime, 90);
    assert.deepEqual(result.actress_list, ["花子"]);
    assert.deepEqual(result.fanart_url_list, ["a.jpg"]);
    assert.deepEqual(result.cover_url_list, ["https://example.test/cover.jpg"]);
    assert.deepEqual(input, original);
  });

  test(browser + " discards conflicting sources beyond 60 days", () => {
    const result = merge({
      avdanyuwiki: { release_date: "2024-01-01" },
      javlib: { release_date: "2024-03-02", title: "Wrong work", genre: ["Wrong tag"] },
      javdb: { release_date: "2024-03-01", title: "Accepted source", genre: ["Accepted tag"] }
    });
    assert.equal(result.jp_title, "Accepted source");
    assert.deepEqual(result.tag_list, ["Accepted tag"]);
  });

  test(browser + " rejects invalid dates before applying precedence", () => {
    assert.equal(merge({
      avbase: { release_date: "2023-02-29" },
      javlib: { release_date: "unknown 2024-01-01" },
      avdanyuwiki: { release_date: "2024-02-29" },
    }).release_date, "2024-02-29");
    const invalid = merge({ javdb: { release_date: "2099-13-01" } });
    assert.equal(invalid.release_date, "");
    assert.deepEqual(invalid.cover_url_list, []);
    assert.deepEqual(invalid.actress_list, []);
  });
}

for (const browser of ["chrome", "firefox"]) {
  test(browser + " reports site failures and merges only successful site data", () => {
    const directory = path.join(__dirname, "../extensions", browser + "_capture");
    const posts = [];
    const event = { addListener() {} };
    const api = {
      runtime: { onMessage: event, onStartup: event, onInstalled: event },
      webNavigation: { onErrorOccurred: event },
      windows: { onRemoved: event },
      tabs: { onUpdated: event, onRemoved: event },
      offscreen: { hasDocument: async () => true },
      storage: { session: { get: async () => ({}) } }
    };
    const context = vm.createContext({
      chrome: api, browser: api, EventSource: class {},
      setTimeout() {}, clearTimeout() {}, console: { log() {}, warn() {}, error() {} },
      fetch(_url, options) {
        posts.push(JSON.parse(options.body));
        return Promise.resolve({ json: async () => ({}) });
      }
    });
    const load = (name) => vm.runInContext(readFileSync(path.join(directory, name), "utf8"), context);
    context.importScripts = (...scripts) => scripts.forEach(load);
    if (browser === "firefox") ["work_capture.js", "merge_work.js"].forEach(load);
    load("background.js");

    vm.runInContext(`
      const testJob = (rid) => ({
        sites: ["javdb", "avbase"], serial: "TEST-001", perSite: {}, challengeSites: new Set(),
        tasks: new Map([
          ["javdb", { mergeRequestId: rid, type: "javdb", tabId: 1, phase: "parse" }],
          ["avbase", { mergeRequestId: rid, type: "avbase", tabId: 2, phase: "parse" }],
        ]),
      });
      const failed = {
        capture_result: {
          status: "Ambiguous", candidates: [{ id: "TEST-001A" }],
          data: { title: "Wrong work", actress: ["Wrong name"] },
        }
      };
      workMergeJobs.set("some", testJob("some"));
      onWorkMergeSiteResult("some", "javdb", failed, 1);
      onWorkMergeSiteResult("some", "avbase", {
        capture_result: WorkCapture.result("Success", "TEST-001", {
          sourceId: "TEST-001", data: { jp_title: "Verified work" },
        })
      }, 2);

      const rejected = testJob("none");
      workMergeJobs.set("none", rejected);
      onWorkMergeSiteResult("none", "javdb", failed, 1);
      failCrawlerTask(rejected.tasks.get("avbase"), "阶段超时", true);
    `, context);

    const [partial, rejected] = posts;
    assert.equal(partial.ok, true);
    assert.equal(partial.merged.jp_title, "Verified work");
    assert.deepEqual(partial.merged.actress_list, []);
    assert.equal(partial.per_site.javdb.status, "Ambiguous");
    assert.equal(partial.per_site.javdb.data, null);
    assert.deepEqual(partial.per_site.javdb.candidates, [{ id: "TEST-001A" }]);
    assert.equal(partial.per_site.avbase.source_id, "TEST-001");
    assert.equal(rejected.ok, false);
    assert.equal(rejected.merged, null);
    assert.equal(rejected.per_site.avbase.status, "Timeout");
  });
}
