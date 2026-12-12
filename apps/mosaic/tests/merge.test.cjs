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
