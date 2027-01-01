// Chrome MV3: business logic follows Firefox; SSE runs in offscreen.html.
importScripts("work_capture.js", "merge_work.js", "image_dimensions.js");

const SERVER_URL = "http://localhost:56790";
const DARKEYE_URL = "http://127.0.0.1:56789";

const pendingCrawlers = new Map();

/** 爬虫专用标签：主框架导航失败时自动 reload 的次数上限（不含首次打开） */
const CRAWLER_TAB_MAX_AUTO_RELOAD = 2;

/** tabId -> { attempts } */
const tabCrawlerReloadState = new Map();
/** 已安排 reload，避免 onErrorOccurred 与 complete 双触发重复计数 */
const tabCrawlerReloadInFlight = new Set();
const pendingCrawlerMessageInFlight = new Set();

function clearTabCrawlerReloadState(tabId) {
  tabCrawlerReloadState.delete(tabId);
  tabCrawlerReloadInFlight.delete(tabId);
}

function getTabCrawlerReloadState(tabId) {
  let s = tabCrawlerReloadState.get(tabId);
  if (!s) {
    s = { attempts: 0, lastError: "" };
    tabCrawlerReloadState.set(tabId, s);
  }
  return s;
}

/**
 * webNavigation.onErrorOccurred 的 error：是否适合自动刷新（证书/用户取消等刷新无效）。
 */
function shouldAutoReloadForNavigationError(errorStr) {
  const u = String(errorStr || "").toUpperCase();
  if (!u) return true;
  if (u.includes("CERT")) return false;
  if (u.includes("SSL")) return false;
  if (u.includes("SEC_ERROR")) return false;
  if (u.includes("MOZILLA_PKIX")) return false;
  if (u.includes("NS_ERROR_CERT")) return false;
  if (u.includes("ABORTED")) return false;
  if (u.includes("CANCELLED")) return false;
  if (u.includes("CANCELED")) return false;
  if (u.includes("BLOCKED_BY_CLIENT")) return false;
  return true;
}

/** 是否为 Chromium 内置错误页（complete 时 tab.url 可见） */
function isChromiumInternalErrorPageUrl(url) {
  if (!url || typeof url !== "string") return false;
  return (
    url.startsWith("chrome-error://") ||
    url.startsWith("chrome://network-error") ||
    url.startsWith("chrome://interstitials/")
  );
}

/**
 * 证书/HSTS/一般 interstitial 不重试；典型网络错误页可试（次数仍受
 * CRAWLER_TAB_MAX_AUTO_RELOAD 限制）。
 */
function chromiumErrorPageAllowsAutoReload(url) {
  if (!url || typeof url !== "string") return false;
  const u = url.toLowerCase();
  if (u.startsWith("chrome://interstitials/ssl")) return false;
  if (u.startsWith("chrome://interstitials/")) return false;
  if (u.startsWith("chrome-error://chromewebdata")) return true;
  if (u.startsWith("chrome://network-error")) return true;
  return false;
}

function abandonPendingCrawlerTab(tabId, reason) {
  if (!pendingCrawlers.has(tabId)) {
    clearTabCrawlerReloadState(tabId);
    return;
  }
  console.warn("DarkEye: 爬虫标签放弃 pending", "tabId=", tabId, "reason=", reason);
  const task = pendingCrawlers.get(tabId);
  failCrawlerTask(task, reason);
}

/**
 * 导航失败：按 error / URL 分类 + 次数限制自动 reload（仅 pending 爬虫标签）。
 * @param {number} tabId
 * @param {string} errorOrUrl
 * @param {"navigation-error"|"error-page-url"} kind
 */
function tryAutoReloadPendingCrawlerTab(tabId, errorOrUrl, kind) {
  if (!pendingCrawlers.has(tabId)) return;
  if (tabCrawlerReloadInFlight.has(tabId)) return;
  // A rapid network-error reload would itself count as another search.
  if (pendingCrawlers.get(tabId)?.minnanoSearch) return;

  const allow =
    kind === "error-page-url"
      ? chromiumErrorPageAllowsAutoReload(errorOrUrl)
      : shouldAutoReloadForNavigationError(errorOrUrl);

  if (!allow) {
    abandonPendingCrawlerTab(
      tabId,
      "error-not-retryable:" + String(errorOrUrl).slice(0, 120)
    );
    return;
  }

  const st = getTabCrawlerReloadState(tabId);
  st.attempts += 1;
  st.lastError = String(errorOrUrl || "").slice(0, 120);
  if (st.attempts > CRAWLER_TAB_MAX_AUTO_RELOAD) {
    const detail = st.lastError ? " (" + st.lastError + ")" : "";
    abandonPendingCrawlerTab(
      tabId,
      "max-auto-reload:" + CRAWLER_TAB_MAX_AUTO_RELOAD + detail
    );
    return;
  }

  tabCrawlerReloadInFlight.add(tabId);
  const delayMs = 500 + st.attempts * 600;
  console.warn(
    "DarkEye: 爬虫标签导航失败将 reload",
    "tabId=",
    tabId,
    "attempt=",
    st.attempts,
    "/",
    CRAWLER_TAB_MAX_AUTO_RELOAD,
    "kind=",
    kind,
    "detail=",
    String(errorOrUrl).slice(0, 200)
  );
  setTimeout(() => {
    if (!pendingCrawlers.has(tabId)) return;
    chrome.tabs
      .reload(tabId, { bypassCache: true })
      .then(() => {
        tabCrawlerReloadInFlight.delete(tabId);
      })
      .catch((err) => {
        tabCrawlerReloadInFlight.delete(tabId);
        abandonPendingCrawlerTab(tabId, "reload-failed: " + err);
      });
  }, delayMs);
}

/** work_merge_fetch：request_id -> { serial, perSite, tabIds, mergeRequestId, ... } */
const workMergeJobs = new Map();
const WORK_MERGE_SITES_ALL = ["javlib", "javdb", "javtxt", "avdanyuwiki", "avbase"];

/** 以下前缀只开 javdb + javtxt + avdanyuwiki（不开 javlib） */
const MERGE_PREFIX_THREE_NO_JAVLIB = [
  "LUXU",
  "SIRO",
  "GANA",
  "MIUM",
  "ARA",
  "MAAN",
  "NAMA",
  "HON",
  "DCV",
  "NTK",
  "AKO",
  "LADY",
  "SUKE",
  "AHSHIRO",
  "POW"
];

/**
 * 去掉 `-`、`_` 后若整串为纯数字（0-9），视为仅适合 javdb 检索的形态。
 */
function isDigitsOnlyAfterStripHyphens(serial) {
  const compact = String(serial).trim().replace(/[-_]/g, "");
  return compact.length > 0 && /^\d+$/.test(compact);
}

/**
 * AVBase 总是参与，其他采集站按番号前缀决定。
 */
function resolveMergeSitesForSerial(serial) {
  const raw = String(serial).trim();
  if (!raw) return WORK_MERGE_SITES_ALL.slice();
  const u = raw.toUpperCase();
  if (u.startsWith("FC2") || u.startsWith("HEYZO")) {
    return ["javdb", "avbase"];
  }
  if (isDigitsOnlyAfterStripHyphens(raw)) {
    return ["javdb", "avbase"];
  }
  if (MERGE_PREFIX_THREE_NO_JAVLIB.some((p) => u.startsWith(p))) {
    return ["javdb", "javtxt", "avdanyuwiki", "avbase"];
  }
  return WORK_MERGE_SITES_ALL.slice();
}

const CRAWLER_MAX_TABS = 12; // Includes the crawler window's home tab.
const CRAWLER_START_MS = 20000;
const CRAWLER_LOAD_MS = 30000;
const CRAWLER_PARSE_MS = 40000;
const CRAWLER_JOB_MS = 100000;
const CRAWLER_CREATE_ATTEMPTS = 3;
const CRAWLER_CIRCUIT_FAILURES = 3;
const crawlerTabs = new Map();
const crawlerCloseTimers = new Map();
const CRAWLER_SUCCESS_CLOSE_MS = 5000;
// 只串行化检查总数和创建标签，防止并发超限。无需等待其他页面加载或关闭。
let crawlerCreateLock = Promise.resolve();
let crawlerCreateFailures = 0;
let crawlerCircuit = null;

/** 桌面 navigate 写入：tabId -> { actress_id?, source? } */
const tabNavigateContext = new Map();

function rememberTabNavigateContext(tabId, context) {
  tabNavigateContext.set(tabId, context);
  return chrome.storage.session.set({ ["navigateContext:" + tabId]: context });
}

async function getTabNavigateContext(tabId) {
  if (tabId === undefined) return null;
  if (tabNavigateContext.has(tabId)) return tabNavigateContext.get(tabId);
  const key = "navigateContext:" + tabId;
  const stored = await chrome.storage.session.get(key);
  return stored[key] || null;
}

async function ensureCrawlerWindowId() {
  if (crawlerWindowId !== null) return crawlerWindowId;
  const url = chrome.runtime.getURL("crawler.html");
  const windows = await chrome.windows.getAll({ populate: true });
  const existing = windows.find((window) => window.tabs?.some((tab) => tab.url === url));
  if (existing) {
    crawlerWindowId = existing.id;
    return existing.id;
  }
  const window = await chrome.windows.create({
    url, type: "normal", state: "minimized",
  });
  crawlerWindowId = window.id;
  return window.id;
}

let crawlerWindowId = null;
let backlogWarningArmed = true;

/** Uint8Array -> base64（避免大文件 String.fromCharCode 爆栈） */
function uint8ToBase64(u8) {
  const CHUNK = 0x8000;
  let s = "";
  for (let i = 0; i < u8.length; i += CHUNK) {
    s += String.fromCharCode.apply(
      null,
      u8.subarray(i, Math.min(i + CHUNK, u8.length))
    );
  }
  return btoa(s);
}

function postCoverFetchResult(request_id, ok, error, content_base64) {
  fetch(`${SERVER_URL}/api/v1/cover-image-fetch-result`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      request_id,
      ok,
      error: error || null,
      content_base64: content_base64 || null,
    }),
  }).catch((err) => {
    console.error("DarkEye: cover-image-fetch-result failed", err);
  });
}

function fetchCoverImageForDesktop(imageUrl, request_id) {
  const minBytes = 5 * 1024;//小于5kb的图片认为是下载失败
  fetch(imageUrl, { credentials: "omit", cache: "no-store" })
    .then((r) => {
      if (!r.ok) {
        postCoverFetchResult(request_id, false, `HTTP ${r.status}`, null);
        return null;
      }
      return r.arrayBuffer();
    })
    .then((buf) => {
      if (!buf) return;
      const u8 = new Uint8Array(buf);
      if (u8.length < minBytes) {
        postCoverFetchResult(request_id, false, "图片过小（小于 5KB）", null);
        return;
      }
      const b64 = uint8ToBase64(u8);
      postCoverFetchResult(request_id, true, null, b64);
    })
    .catch((e) => {
      console.error("DarkEye: fetchCoverImageForDesktop", e);
      postCoverFetchResult(request_id, false, String(e), null);
    });
}

function postWorkMergeResult(payload) {
  return fetch(`${SERVER_URL}/api/v1/work-merge-result`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(payload),
  })
    .then((r) => r.json())
    .catch((err) => {
      console.error("DarkEye: work-merge-result failed", err);
      throw err;
    });
}

function clearWorkMergeTimer(job) {
  if (job && job.mergeTimeoutId != null) {
    clearTimeout(job.mergeTimeoutId);
    job.mergeTimeoutId = null;
  }
}

function finishWorkMergeJob(requestId, ok, merged, serial, error) {
  const job = workMergeJobs.get(requestId);
  if (job) clearWorkMergeTimer(job);
  const perSite = job?.perSite || {};
  workMergeJobs.delete(requestId);
  postWorkMergeResult({
    request_id: requestId,
    ok,
    merged: merged || null,
    per_site: perSite,
    error: error || null,
    serial_number: serial || "",
  }).catch(() => {});
}

function runWorkMergeAndFinish(requestId) {
  const job = workMergeJobs.get(requestId);
  if (!job || job.finalized) return;
  job.finalized = true;
  clearWorkMergeTimer(job);

  let merged = null;
  let ok = true;
  let errMsg = null;
  try {
    const siteData = Object.fromEntries(
      Object.entries(job.perSite).filter(([, capture]) => capture.ok)
        .map(([site, capture]) => [site, capture.data])
    );
    if (Object.keys(siteData).length) {
      merged = mergeCrawlResultsNoTranslate(siteData, job.serial);
    } else {
      ok = false;
      errMsg = Object.entries(job.perSite).map(([site, capture]) => site + " " + capture.status + (capture.detail ? " (" + capture.detail + ")" : "")).join(", ");
    }
    console.log(
      "DarkEye: work_merge merged",
      "request_id=" + requestId,
      "serial=" + (job.serial || ""),
      merged
    );
  } catch (e) {
    ok = false;
    errMsg = String(e);
    console.error("DarkEye: mergeCrawlResultsNoTranslate", e);
  }
  finishWorkMergeJob(requestId, ok, merged, job.serial, errMsg);
}

function onWorkMergeSiteResult(requestId, web, message, sourceTabId) {
  const job = workMergeJobs.get(requestId);
  const task = job?.tasks.get(web);
  if (!task || task.tabId !== sourceTabId || task.done) return;
  finishWorkMergeSite(task, WorkCapture.fromMessage(message, job.serial));
}

function finishWorkMergeSite(task, capture) {
  const job = workMergeJobs.get(task.mergeRequestId);
  if (!job || job.finalized || task.done) return;
  job.perSite[task.type] = capture;
  if (!capture.ok) console.warn("DarkEye: 站点采集失败", task.type, capture.status, capture.detail);
  const shouldClose = capture.ok || task.type === "avdanyuwiki" ||
    (task.type === "javtxt" && capture.status === WorkCapture.statuses.NotFound);
  finishCrawlerTask(task, shouldClose);
  if (job.sites.every((site) => Object.hasOwn(job.perSite, site))) {
    runWorkMergeAndFinish(task.mergeRequestId);
  }
}

function startWorkMergeFetch(requestId, serial) {
  if (workMergeJobs.has(requestId)) return;
  const sites = resolveMergeSitesForSerial(serial);
  const job = {
    serial: String(serial),
    sites,
    challengeSites: new Set(),
    perSite: {},
    tasks: new Map(),
    finalized: false,
  };
  workMergeJobs.set(requestId, job);
  console.log("DarkEye: 爬虫任务启用站点", sites.join(","), "serial=", serial);
  const urls = {
    avbase: "https://www.avbase.net/works?q=" + encodeURIComponent(String(serial).trim()),
    javlib:
      "https://www.javlibrary.com/cn/vl_searchbyid.php?keyword=" +
      String(serial),
    javdb: "https://javdb.com/search?q=" + encodeURIComponent(String(serial).trim()),
    javtxt:
      "https://javtxt.com/search?type=id&q=" +
      encodeURIComponent(String(serial)),
    avdanyuwiki:
      "https://avdanyuwiki.com/?s=" +
      encodeURIComponent(
        globalThis.convertFanzaForAvdanyuwiki(String(serial))
      ),
  };

  job.mergeTimeoutId = setTimeout(() => {
    for (const task of job.tasks.values()) {
      failCrawlerTask(task, "global_deadline: 采集任务已到总截止时间", true);
    }
  }, CRAWLER_JOB_MS);
  for (const site of sites) {
    const task = { type: site, serial: job.serial, mergeRequestId: requestId };
    job.tasks.set(site, task);
    addTabInCrawlerWindow(urls[site], task);
  }
}

function notifyCrawlerBacklog(count) {
  if (count >= CRAWLER_MAX_TABS && backlogWarningArmed) {
    backlogWarningArmed = false;
    fetch(`${DARKEYE_URL}/api/v1/crawler-backlog-warning`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        browser: "chrome",
        count,
        threshold: CRAWLER_MAX_TABS,
      }),
    }).catch((err) => {
      console.error("DarkEye: crawler-backlog-warning failed", err);
    });
  }
  if (count < CRAWLER_MAX_TABS) {
    backlogWarningArmed = true;
  }
}

function maybeNotifyCrawlerBacklog() {
  if (crawlerWindowId === null) return;
  chrome.tabs.query({ windowId: crawlerWindowId })
    .then((tabs) => notifyCrawlerBacklog(tabs.length))
    .catch((err) => {
      console.error("DarkEye: maybeNotifyCrawlerBacklog", err);
    });
}

function finishCrawlerTask(task, shouldClose = false) {
  if (task.done) return;
  task.done = true;
  clearTimeout(task.timer);
  if (task.tabId !== undefined) {
    pendingCrawlers.delete(task.tabId);
    clearTabCrawlerReloadState(task.tabId);
    crawlerTabs.delete(task.tabId);
    // Failed Minnano tabs are useless and would fill the crawler window.
    if (task.type === "minnano") closeCrawlerTab(task.tabId, { force: true });
    else if (shouldClose) closeCrawlerTab(task.tabId, { site: task.type });
  }
}

function failCrawlerTask(task, reason, timeout = false) {
  if (!task || task.done) return;
  const phaseName = { startup: "任务启动", page_load: "页面加载", parse: "数据解析" }[task.phase];
  const detail = task.phase + " " + phaseName + "：" + reason;
  if (task.mergeRequestId) {
    const challenged = workMergeJobs.get(task.mergeRequestId)?.challengeSites.has(task.type);
    const status = challenged ? WorkCapture.statuses.AccessRequired
      : timeout ? WorkCapture.statuses.Timeout : WorkCapture.statuses.ParseError;
    finishWorkMergeSite(task, WorkCapture.result(status, task.serial, { detail }));
    return;
  }
  finishCrawlerTask(task);
  const actressId = task.context?.actress_http_request_id;
  const requestId = actressId || task.apiRequestId;
  if (!requestId) return;
  const endpoint = actressId ? "actress-fetch-result" : "top-actresses-result";
  fetch(`${SERVER_URL}/api/v1/${endpoint}`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      request_id: requestId, ok: false, error: phaseName + "：" + reason,
      ...(actressId ? { actress_jp_name: task.serial } : { names: [] }),
    }),
  }).catch(console.error);
}

function setCrawlerPhase(task, phase, milliseconds) {
  clearTimeout(task.timer);
  task.phase = phase;
  task.timer = setTimeout(() => failCrawlerTask(task, "阶段超时", true), milliseconds);
}

function cancelCrawlerClose(tabId) {
  const pending = crawlerCloseTimers.get(tabId);
  if (!pending) return;
  clearTimeout(pending.timer);
  crawlerCloseTimers.delete(tabId);
}

function closeCrawlerTab(tabId, { force = false, site } = {}) {
  cancelCrawlerClose(tabId);
  const timer = setTimeout(() => {
    crawlerCloseTimers.delete(tabId);
    chrome.tabs.remove(tabId).catch(() => {});
  }, CRAWLER_SUCCESS_CLOSE_MS);
  crawlerCloseTimers.set(tabId, { timer, force, site });
}

function classifyCrawlerCreateError(error) {
  const message = String(error);
  if (/no window with id|invalid window id|window.*(?:closed|not found|does not exist)|invalid window/i.test(message)) {
    return "window_closed";
  }
  if (/permission|denied|not allowed|prohibited|cannot access/i.test(message)) return "permission";
  if (/out of memory|insufficient resources|resource exhausted|too many (?:tabs|windows)|quota/i.test(message)) {
    return "resource";
  }
  if (/temporar|timeout|timed out|ipc|receiving end|message port|disconnected/i.test(message)) {
    return "temporary";
  }
  return "create_failed";
}

// Space automatic searches independently of tab lifetime. Direct detail URLs
// and other sites can start while a search is cooling down.
const MINNANO_HOME = "https://www.minnano-av.com/";
const manualMinnanoSearches = new Map();
const MINNANO_SEARCH_INTERVAL_MS = 8000;
const MINNANO_BACKOFF_MS = 15000;
let nextMinnanoSearchAt = 0;

function handleMinnanoLimit(message, sender) {
  const task = crawlerTabs.get(sender.tab?.id);
  if (!task?.minnanoSearch || task.done ||
      task.context.actress_http_request_id !== message.context?.actress_http_request_id) return;
  if (task.waitingForRetry) return;
  nextMinnanoSearchAt = Date.now() + MINNANO_BACKOFF_MS;
  if (task.retriedLimit) {
    failCrawlerTask(task, "Minnano-AV 搜索间隔过短，请稍后重试");
    return;
  }
  task.retriedLimit = true;
  task.waitingForRetry = true;
  task.retryUrl = sender.tab.url;
  createCrawlerTab(task);
}

async function launchCrawlerTab(task) {
  if (task.done) return;
  if (crawlerCircuit) return failCrawlerTask(task, crawlerCircuit);
  if (task.minnanoSearch && nextMinnanoSearchAt > Date.now()) {
    setTimeout(() => createCrawlerTab(task), nextMinnanoSearchAt - Date.now());
    return;
  }
  let windowId;
  try {
    if (task.waitingForRetry) {
      const tab = await chrome.tabs.get(task.tabId);
      if (task.done) return;
      if (!task.retryUrl || tab.url !== task.retryUrl || tab.pendingUrl)
        return failCrawlerTask(task, "Minnano-AV 搜索页已切换，取消重试");
      task.waitingForRetry = false;
      nextMinnanoSearchAt = Date.now() + MINNANO_SEARCH_INTERVAL_MS;
      pendingCrawlers.set(tab.id, task);
      chrome.tabs.update(tab.id, { url: MINNANO_HOME }).catch(error => failCrawlerTask(task, String(error)));
      return;
    }
    windowId = await ensureCrawlerWindowId();
    const tabs = await chrome.tabs.query({ windowId });
    if (task.done) return;
    notifyCrawlerBacklog(tabs.length);
    if (tabs.length >= CRAWLER_MAX_TABS) {
      return failCrawlerTask(task, "crawler_tab_limit: 采集窗口标签已满，请关闭多余标签后重试");
    }
    const tab = await chrome.tabs.create({ windowId, url: "about:blank", active: false });
    if (tab?.id === undefined) throw new Error("Browser returned no tab ID");
    task.tabId = tab.id;
    crawlerTabs.set(tab.id, task);
    if (task.done) {
      crawlerTabs.delete(tab.id);
      chrome.tabs.remove(tab.id).catch(() => {});
      return;
    }
    setCrawlerPhase(task, "page_load", CRAWLER_LOAD_MS);
    pendingCrawlers.set(tab.id, task);
    if (task.mergeRequestId && task.type === "avbase") {
      workMergeJobs.get(task.mergeRequestId).avbaseTabId = tab.id;
    }
    if (task.minnanoSearch) nextMinnanoSearchAt = Date.now() + MINNANO_SEARCH_INTERVAL_MS;
    chrome.tabs.update(tab.id, { url: task.url }).catch((error) => {
      failCrawlerTask(task, String(error));
    });
    crawlerCreateFailures = 0;
    notifyCrawlerBacklog(tabs.length + 1);
  } catch (error) {
    const kind = classifyCrawlerCreateError(error);
    if (kind === "window_closed" && windowId === crawlerWindowId) {
      crawlerWindowId = null;
    }
    if (kind === "resource") {
      crawlerCircuit = "crawler_resource_paused: 浏览器资源不足，释放资源后重新加载采集扩展";
    } else if (kind !== "permission" && ++crawlerCreateFailures >= CRAWLER_CIRCUIT_FAILURES) {
      crawlerCircuit = "crawler_circuit_open: 连续创建失败，请检查浏览器并重新加载采集扩展";
    }
    if (task.done) return;
    task.attempts += 1;
    if (crawlerCircuit || !["window_closed", "temporary"].includes(kind) ||
        task.attempts >= CRAWLER_CREATE_ATTEMPTS) {
      failCrawlerTask(task, crawlerCircuit || kind + ": " + error);
    } else {
      setTimeout(() => createCrawlerTab(task), 250 * 2 ** (task.attempts - 1));
    }
  }
}

function createCrawlerTab(task) {
  crawlerCreateLock = crawlerCreateLock.then(() => launchCrawlerTab(task)).catch(console.error);
}

function addTabInCrawlerWindow(url, task) {
  task.url = url;
  task.attempts = 0;
  setCrawlerPhase(task, "startup", task.minnanoSearch ? 30000 : CRAWLER_START_MS);
  createCrawlerTab(task);
}

/**
 * HTTP GET /api/v1/actress/{jp}：服务端经 SSE 下发 minnano_actress_fetch；可有 minnano_url 直达详情。
 * context 带 actress_http_request_id，回传走 /api/v1/actress-fetch-result（persist: false）。
 */
function startMinnanoActressHttpFetch(requestId, actressJpName, minnanoUrlFragment) {
  const jp = String(actressJpName || "").trim();
  if (!jp) return;
  const mid = String(minnanoUrlFragment || "").trim();
  const url = mid ? MINNANO_HOME + "actress" + mid + ".html" : MINNANO_HOME;
  const httpCtx = {
    actress_http_request_id: String(requestId),
    persist: false,
    actress_jp_name: jp,
  };
  if (mid) {
    httpCtx.minnano_url = mid;
  }
  addTabInCrawlerWindow(url, {
    type: "minnano",
    minnanoSearch: !mid,
    serial: jp,
    context: httpCtx,
  });
  console.log("DarkEye: minnano_actress_fetch", requestId, jp);
}

/**
 * HTTP GET /api/v1/top-actresses：打开 javtxt 热门页，回传走 /api/v1/top-actresses-result。
 */
function startJavtxtTopActressesHttpFetch(requestId) {
  const rid = String(requestId || "").trim();
  if (!rid) return;
  const url = "https://javtxt.com/top-actresses";
  addTabInCrawlerWindow(url, {
    type: "javtxt-top-actresses",
    serial: "",
    context: {},
    apiRequestId: rid,
  });
  console.log("DarkEye: javtxt_top_actresses_fetch", rid);
}

function handleCommand(data) {//处理服务器发送来的命令
  if (data.type === "navigate") {
    const url = data.url;
    const target = data.target || "new_tab";
    const ctx = data.context || null;

    if (target === "new_tab" && url?.startsWith(MINNANO_HOME + "search_result.php?")) {
      const query = new URL(url).searchParams;
      const jpName = query.get("search_word")?.trim();
      if (jpName && query.get("search_scope") === "actress") {
        // Keep the editor context, but leave result selection and capture to the user.
        chrome.tabs.create({ url: "about:blank" }).then(async tab => {
          if (ctx) await rememberTabNavigateContext(tab.id, ctx);
          manualMinnanoSearches.set(tab.id, jpName);
          await chrome.tabs.update(tab.id, { url: MINNANO_HOME });
        }).catch(console.error);
        return;
      }
    }
    if (target === "new_tab") {
      chrome.tabs.create({ url: url }).then((tab) => {
          if (ctx != null && tab && tab.id !== undefined) {
            return rememberTabNavigateContext(tab.id, ctx);
          }
      }).catch(console.error);
    } else if (target === "current_tab") {
        chrome.tabs.query({active: true, currentWindow: true}).then((tabs) => {
            if (tabs[0]) {
                const tid = tabs[0].id;
                chrome.tabs.update(tid, { url: url }).then(() => {
                  return rememberTabNavigateContext(tid, ctx);
                }).catch(console.error);
            }
        });
    }
  }
  if (data.type === "work_merge_fetch") {
    const requestId = data.request_id;
    const serial = data.serial_number;
    if (requestId && serial != null && serial !== "") {
      console.log("DarkEye: 开始爬虫任务", requestId, serial);
      startWorkMergeFetch(String(requestId), serial);
    }
  }
  if (data.type === "minnano_actress_fetch") {
    const requestId = data.request_id;
    const name = data.actress_jp_name;
    const minnanoUrl =
      data.minnano_url != null && data.minnano_url !== undefined
        ? String(data.minnano_url)
        : "";
    if (requestId && name != null && String(name).trim() !== "") {
      startMinnanoActressHttpFetch(String(requestId), String(name), minnanoUrl);
    }
  }
  if (data.type === "javtxt_top_actresses_fetch") {
    const requestId = data.request_id;
    if (
      requestId != null &&
      requestId !== undefined &&
      String(requestId).trim() !== ""
    ) {
      startJavtxtTopActressesHttpFetch(String(requestId));
    }
  }
  if (data.type === "fetch_image_dimensions" && data.url && data.request_id) {
    reportImageDimensions(SERVER_URL, data.url, data.request_id).catch((error) => {
      console.error("DarkEye: image-dimensions-result failed", error);
    });
  }
  if (data.type === "fetch_cover_image") {
    const imageUrl = data.url;
    const request_id = data.request_id;
    if (imageUrl && request_id) {
      console.log("DarkEye: fetch_cover_image", request_id);
      fetchCoverImageForDesktop(imageUrl, request_id);
    }
  }
}

function startCrawlerParsing(tabId) {
  const task = crawlerTabs.get(tabId);
  if (task && !task.done && task.phase === "page_load") {
    setCrawlerPhase(task, "parse", task.mergeRequestId ? CRAWLER_PARSE_MS : 60000);
  }
}

function crawlerMessageMayHaveNavigated(error) {
  return /message port closed before a response was received/i.test(String(error));
}

/**
 * minnano：complete 有时早于 content script 注册 onMessage，导致 sendMessage 丢包。
 * 使用有限次重试（间隔递增）。
 */
function sendMinnanoActressAutoMessage(tabId, msg, serial) {
  const maxAttempts = 6;
  function trySend(attemptNum) {
    if (!crawlerTabs.has(tabId) || crawlerTabs.get(tabId).done) return;
    chrome.tabs
      .sendMessage(tabId, msg)
      .then(() => {
        startCrawlerParsing(tabId);
        console.log(
          "DarkEye: minnano sendMessage ok tabId=",
          tabId,
          "jp=",
          serial,
          "attempt=",
          attemptNum
        );
      })
      .catch((err) => {
        if (crawlerMessageMayHaveNavigated(err)) {
          startCrawlerParsing(tabId);
          return;
        }
        if (attemptNum < maxAttempts) {
          const wait = 100 * attemptNum;
          console.warn(
            "DarkEye: minnano sendMessage failed; retry",
            attemptNum + 1,
            "in",
            wait,
            "ms",
            err
          );
          setTimeout(() => trySend(attemptNum + 1), wait);
        } else {
          console.error(
            "DarkEye: minnano sendMessage FAILED after",
            maxAttempts,
            "attempts tabId=",
            tabId,
            err
          );
          failCrawlerTask(crawlerTabs.get(tabId), "sendMessage-failed: " + err);
        }
      });
  }
  trySend(1);
}

function sendCrawlerMessageWithRetry(tabId, msg, label) {
  const maxAttempts = 6;
  pendingCrawlerMessageInFlight.add(tabId);

  function finishSuccess(attemptNum) {
    console.log(
      "DarkEye: crawler sendMessage ok",
      label,
      "tabId=",
      tabId,
      "attempt=",
      attemptNum
    );
    startCrawlerParsing(tabId);
    pendingCrawlerMessageInFlight.delete(tabId);
    pendingCrawlers.delete(tabId);
    clearTabCrawlerReloadState(tabId);
  }

  function finishFailure(err) {
    pendingCrawlerMessageInFlight.delete(tabId);
    console.error(
      "DarkEye: crawler sendMessage FAILED after",
      maxAttempts,
      "attempts",
      label,
      "tabId=",
      tabId,
      err
    );
    abandonPendingCrawlerTab(tabId, "sendMessage-failed:" + label);
  }

  function trySend(attemptNum) {
    if (!pendingCrawlers.has(tabId)) return;
    chrome.tabs
      .sendMessage(tabId, msg)
      .then(() => finishSuccess(attemptNum))
      .catch((err) => {
        if (crawlerMessageMayHaveNavigated(err)) {
          finishSuccess(attemptNum);
          return;
        }
        if (attemptNum < maxAttempts && pendingCrawlers.has(tabId)) {
          const wait = 100 * attemptNum;
          console.warn(
            "DarkEye: crawler sendMessage failed; retry",
            label,
            "tabId=",
            tabId,
            "attempt=",
            attemptNum + 1,
            "in",
            wait,
            "ms",
            err
          );
          setTimeout(() => trySend(attemptNum + 1), wait);
          return;
        }
        finishFailure(err);
      });
  }

  trySend(1);
}

// 主框架导航失败：仅处理专用爬虫窗口内待下发的标签（pendingCrawlers）
chrome.webNavigation.onErrorOccurred.addListener((details) => {
  if (details.frameId !== 0 || details.url === "about:blank") return;
  // A redirect can cancel the previous navigation before the real page loads.
  if (/ABORTED|CANCELLED|CANCELED|BINDING_REDIRECTED/i.test(details.error || "")) return;
  if (!pendingCrawlers.has(details.tabId)) return;
  tryAutoReloadPendingCrawlerTab(
    details.tabId,
    details.error || "",
    "navigation-error"
  );
});

// 监听页面加载完成，启动对应爬虫 content script
chrome.tabs.onUpdated.addListener((tabId, changeInfo, tab) => {
  const pendingClose = crawlerCloseTimers.get(tabId);
  if (pendingClose && !pendingClose.force && (changeInfo.url || changeInfo.status === "loading")) {
    // 站内刷新或跳转保留关闭倒计时，离开采集站点则取消。
    const url = changeInfo.url || tab.url;
    const sameSite =
      (pendingClose.site === "javlib" && /^https?:\/\/(?:[\w-]+\.)*javlibrary\.com(?:\/|$)/i.test(url)) ||
      (pendingClose.site === "javtxt" && /^https?:\/\/(?:[\w-]+\.)*javtxt\.com(?:\/|$)/i.test(url)) ||
      (pendingClose.site === "avdanyuwiki" && /^https?:\/\/(?:[\w-]+\.)*avdanyuwiki\.com(?:\/|$)/i.test(url));
    if (!sameSite) cancelCrawlerClose(tabId);
  }
  if (changeInfo.status === "complete" && manualMinnanoSearches.has(tabId) && tab.url !== "about:blank") {
    const jpName = manualMinnanoSearches.get(tabId);
    manualMinnanoSearches.delete(tabId);
    if (tab.url === MINNANO_HOME) {
      chrome.tabs.sendMessage(tabId, { command: "minnano-manual-search", jpName }).catch(console.error);
    }
  }
  if (
    changeInfo.status === "complete" &&
    crawlerWindowId !== null &&
    tab.windowId === crawlerWindowId
  ) {
    maybeNotifyCrawlerBacklog();
  }
  if (changeInfo.status === "complete" && pendingCrawlers.has(tabId)) {
    if (pendingCrawlerMessageInFlight.has(tabId)) {
      return;
    }
    const pageUrl = (tab && tab.url) || "";
    if (pageUrl === "about:blank") return;
    if (isChromiumInternalErrorPageUrl(pageUrl)) {
      tryAutoReloadPendingCrawlerTab(tabId, pageUrl, "error-page-url");
      return;
    }

    const task = pendingCrawlers.get(tabId);
    // 根据任务类型分发不同的指令，并透传 serial
    if (task.type === "avbase") {
      sendCrawlerMessageWithRetry(
        tabId,
        { command: "avbase-dvdid", serial: task.serial, mergeRequestId: task.mergeRequestId },
        "avbase"
      );
    } else if (task.type === "javlib") {
        const msg = { command: "javlibrary-dvdid", serial: task.serial };
        if (task.mergeRequestId) msg.mergeRequestId = task.mergeRequestId;
        sendCrawlerMessageWithRetry(tabId, msg, "javlib");
        console.log("javlib爬虫开始:" + tabId);
    } else if (task.type === "javdb") {
        const msg = { command: "javdb-dvdid", serial: task.serial };
        if (task.mergeRequestId) msg.mergeRequestId = task.mergeRequestId;
        sendCrawlerMessageWithRetry(tabId, msg, "javdb");
        console.log("javdb爬虫开始:" + tabId);
    } else if (task.type === "javtxt") {
        const msg = { command: "javtxt-dvdid", serial: task.serial };
        if (task.mergeRequestId) msg.mergeRequestId = task.mergeRequestId;
        sendCrawlerMessageWithRetry(tabId, msg, "javtxt");
      console.log("javtxt爬虫开始:" + tabId);
    } else if (task.type === "javtxt-top-actresses") {
      const msg = { command: "javtxt-parse-top-actresses" };
      if (task.apiRequestId) {
        msg.request_id = task.apiRequestId;
      }
      sendCrawlerMessageWithRetry(tabId, msg, "javtxt-top-actresses");
      console.log("javtxt top-actresses:" + tabId);
    } else if (task.type === "avdanyuwiki") {
        const msg = { command: "avdanyuwiki-dvdid", serial: task.serial };
        if (task.mergeRequestId) msg.mergeRequestId = task.mergeRequestId;
        sendCrawlerMessageWithRetry(tabId, msg, "avdanyuwiki");
      console.log("avdanyuwiki爬虫开始:" + tabId);
    } else if (task.type === "minnano") {
      const msg = {
        command: "minnano-actress-auto",
        jpName: task.serial,
        context: Object.assign({ persist: true }, task.context || {}),
      };
      sendMinnanoActressAutoMessage(tabId, msg, task.serial);
      console.log("minnano爬虫开始:" + tabId);
    }

    // 注意：如果我们采用 Content Script 自动接力模式，这里可能不需要删除，每次刷新时判断有无任务，有就处理，直接任务全部结束
    // 为了防止多次触发，通常还是删除，依赖页面内的 sessionStorage 自动接力
    if (task.type === "minnano") {
      pendingCrawlers.delete(tabId);
      clearTabCrawlerReloadState(tabId);
    }
  }
});

// 窗口关闭时重置专用爬虫窗口 ID 与 Promise
chrome.windows.onRemoved.addListener((windowId) => {
  if (windowId === crawlerWindowId) {
    crawlerWindowId = null;
    backlogWarningArmed = true;
  }
});

chrome.tabs.onRemoved.addListener((tabId) => {
  cancelCrawlerClose(tabId);
  manualMinnanoSearches.delete(tabId);
  const task = crawlerTabs.get(tabId);
  crawlerTabs.delete(tabId);
  if (task) task.tabId = undefined;
  failCrawlerTask(task, "tab_closed: 采集标签已关闭");
  tabNavigateContext.delete(tabId);
  chrome.storage.session.remove("navigateContext:" + tabId).catch(console.error);
  pendingCrawlers.delete(tabId);
  pendingCrawlerMessageInFlight.delete(tabId);
  clearTabCrawlerReloadState(tabId);
  if (crawlerWindowId !== null) {
    maybeNotifyCrawlerBacklog();
  }
});

function sendMinnanoCapture(message, sender, sendResponse, tabCtx) {
    const msgCtx = message.context || {};
    const context = Object.assign({}, tabCtx, msgCtx);
    const httpRid = context.actress_http_request_id;
    if (httpRid) {
        const syncBody = {
            request_id: String(httpRid),
            ok: !message.error,
            actress_jp_name: context.actress_jp_name || null,
            data: message.error ? null : message.data,
            error: message.error || null,
        };
        fetch(`${SERVER_URL}/api/v1/actress-fetch-result`, {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify(syncBody),
        })
            .then((response) => {
                if (!response.ok) {
                    throw new Error(`HTTP ${response.status}`);
                }
                return response.json();
            })
            .then((data) => {
                console.log("DarkEye: actress-fetch-result sent", data);
                sendResponse({ ok: true, data });
                // GET /api/v1/actress/... 同步查询：回传成功后关闭女优标签
                if (sender.tab && sender.tab.id !== undefined) {
                    const tid = sender.tab.id;
                    const task = crawlerTabs.get(tid);
                    if (task) finishCrawlerTask(task, syncBody.ok);
                    else if (syncBody.ok) closeCrawlerTab(tid, { force: true });
                }
            })
            .catch((error) => {
                console.error("DarkEye: Failed to send actress-fetch-result", error);
                sendResponse({ ok: false, error: String(error) });
            });
        return;
    }
    const payload = {
        context,
        url: sender.tab && sender.tab.url ? sender.tab.url : "",
    };
    if (message.error) {
        payload.error = message.error;
    } else {
        payload.data = message.data;
    }
    fetch(`${DARKEYE_URL}/api/v1/minnano-actress-capture`, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(payload),
    })
        .then((response) => response.json())
        .then((data) => {
            console.log("DarkEye: minnano actress capture sent", data);
            sendResponse({ ok: true, data });
            // 桌面「单个女优」自动爬取（persist）：回传成功后与 send_crawler_result 一致，延迟关标签
            const mergedCtx = Object.assign({}, tabCtx, msgCtx);
            if (
                (mergedCtx.persist || mergedCtx.actress_id != null) &&
                !message.error &&
                sender.tab &&
                sender.tab.id !== undefined
            ) {
                const tid = sender.tab.id;
                const task = crawlerTabs.get(tid);
                if (task) finishCrawlerTask(task, true);
                else closeCrawlerTab(tid, { force: true });
            }
        })
        .catch((error) => {
            console.error("DarkEye: Failed to send minnano capture", error);
            sendResponse({ ok: false, error: String(error) });
        });
}

// 接收 content script 消息，转发到本地服务器
chrome.runtime.onMessage.addListener((message, sender, sendResponse) => {
  if (message?.type === "crawler_keepalive") return;
  if (message && message.type === "sse_command" && message.payload) {
    try {
      handleCommand(message.payload);
    } catch (e) {
      console.error("DarkEye: Failed to handle SSE command", e);
    }
    return;
  }

//这个是向服务器发送的消息
    if (["avdanyuwiki-ready", "avbase-ready", "javtxt-ready"].includes(message.command)) {
        const site = message.command.split("-")[0];
        const tabId = sender.tab?.id;
        const task = pendingCrawlers.get(tabId);
        if (task?.type === site && !pendingCrawlerMessageInFlight.has(tabId)) {
            sendCrawlerMessageWithRetry(tabId, {
                command: site + "-dvdid", serial: task.serial, mergeRequestId: task.mergeRequestId
            }, task.type);
        }
        return false;
    }
    if (message.command === "check_existence") {
        // 批量检查番号是否存在于本地数据库
        fetch(`${DARKEYE_URL}/api/v1/check_existence`, {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ items: message.items })
        })
        .then(res => res.json())
        .then(data => sendResponse(data))
        .catch(err => sendResponse({ error: err.message }));

        return true; // Async response
    }
    if (message.command === "capture_one") {
        fetch(`${DARKEYE_URL}/api/v1/capture/one`, {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify(message.payload)
        })
        .then(async res => {
            const data = await res.json();
            if (!res.ok) throw new Error(data.detail || `HTTP ${res.status}`);
            return data;
        })
        .then(data => sendResponse(data))
        .catch(err => sendResponse({ error: err.message }));
        return true; // Async response
    }
    if (message.command === "get_tab_context") {
        const tabId = sender.tab && sender.tab.id;
        getTabNavigateContext(tabId)
            .then((context) => sendResponse({ context }))
            .catch((error) => sendResponse({ context: null, error: String(error) }));
        return true;
    }
    if (message.command === "capture_minnano_actress" && message.error === "minnano_rate_limited") {
        handleMinnanoLimit(message, sender);
        sendResponse({ ok: true });
        return false;
    }
    if (message.command === "capture_minnano_actress") {
        const tabId = sender.tab && sender.tab.id;
        getTabNavigateContext(tabId)
            .then((context) => sendMinnanoCapture(message, sender, sendResponse, context || {}))
            .catch((error) => sendResponse({ ok: false, error: String(error) }));
        return true;
    }
    if (message.command === "notify-cloudflare-challenge") {
        const tabUrl =
            sender.tab && sender.tab.url ? String(sender.tab.url) : "";
        if (message.site === "avbase") {
            const job = workMergeJobs.get(message.merge_request_id);
            const tabId = sender.tab?.id;
            if (!job || job.finalized || tabId === undefined || tabId !== job.avbaseTabId ||
                !tabUrl.startsWith("https://www.avbase.net/works")) return false;
        }
        const activeJob = workMergeJobs.get(message.merge_request_id);
        if (activeJob?.tasks.get(message.site)?.tabId === sender.tab?.id &&
            sender.tab?.id !== undefined) {
            activeJob.challengeSites.add(message.site);
        }
        const body = {
            url: tabUrl,
            site: message.site != null ? String(message.site) : "",
            phase: message.phase != null ? String(message.phase) : "",
            serial: message.serial != null ? String(message.serial) : "",
            merge_request_id:
                message.merge_request_id != null
                    ? String(message.merge_request_id)
                    : "",
        };
        fetch(`${DARKEYE_URL}/api/v1/cloudflare-challenge-notify`, {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify(body),
        }).catch((err) => {
            console.error("DarkEye: cloudflare-challenge-notify failed", err);
        });
        return false;
    }
    // send_crawler_result：作品任务回传走 work_merge，热门女优任务走 top-actresses-result。
    if (message.command === "send_crawler_result") {
        if (message.merge_request_id && message.web) {
            const rid = message.merge_request_id;
            const web = message.web;
            if (WORK_MERGE_SITES_ALL.indexOf(web) >= 0) {
                const job = workMergeJobs.get(rid);
                if (
                    job &&
                    job.sites &&
                    job.sites.indexOf(web) >= 0
                ) {
                    const srcTid =
                        sender.tab && sender.tab.id !== undefined
                            ? sender.tab.id
                            : undefined;
                    if (srcTid === undefined || job.tasks.get(web)?.tabId !== srcTid) return false;
                    if (web === "avbase") {
                        const url = sender.url || sender.tab?.url || "";
                        if (srcTid === undefined || srcTid !== job.avbaseTabId ||
                            !url.startsWith("https://www.avbase.net/works")) return false;
                        sendResponse({ ok: true });
                    }
                    onWorkMergeSiteResult(
                        rid,
                        web,
                        message,
                        srcTid
                    );
                }
                return false;
            }
        }
        const topApiRid =
            message.web === "javtxt-top-actresses" && message.request_id
                ? String(message.request_id).trim()
                : "";
        console.log("DarkEye: send_crawler_result", message);
        if (topApiRid === "") {
            console.warn(
                "DarkEye: 跳过上传（非 work 合并路径且无 top-actresses request_id） web=",
                message.web
            );
            return false;
        }
        const inner = message.data || {};
        const names = Array.isArray(inner.names) ? inner.names : [];
        const topPayload = {
            request_id: topApiRid,
            ok: !!message.result,
            names: names,
        };
        if (inner.error) {
            topPayload.error = String(inner.error);
        }
        fetch(`${SERVER_URL}/api/v1/top-actresses-result`, {
            method: "POST",
            headers: {
                "Content-Type": "application/json"
            },
            body: JSON.stringify(topPayload),
        })
        .then(response => response.json())
        .then(data => {
            console.log("DarkEye: top-actresses-result ok", data);
            if (sender.tab && sender.tab.id) {
                const task = crawlerTabs.get(sender.tab.id);
                if (task) finishCrawlerTask(task, topPayload.ok);
            }
        })
        .catch(error => {
            console.error("DarkEye: top-actresses-result failed", error);
        });
    }
});

async function ensureOffscreen() {
  if (chrome.offscreen && chrome.offscreen.hasDocument) {
    const hasDoc = await chrome.offscreen.hasDocument();
    if (hasDoc) return;
  }
  try {
    await chrome.offscreen.createDocument({
      url: "offscreen.html",
      reasons: ["DOM_SCRAPING"],
      justification: "SSE connection to receive DarkEye server commands",
    });
  } catch (e) {
    console.error("DarkEye: Failed to create offscreen document", e);
  }
}

chrome.runtime.onStartup.addListener(() => {
  ensureOffscreen();
});

chrome.runtime.onInstalled.addListener(() => {
  ensureOffscreen();
});

ensureOffscreen();
