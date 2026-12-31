(() => {
  const { statuses, result } = WorkCapture;
  const runtime = (globalThis.browser || globalThis.chrome).runtime;
  const workPath = /^\/works\/(?:[^/:]+:)?([^/:]+)\/?$/i;
  const taskKey = "darkeye-avbase-cover-task";
  const titleSelector = 'a.block[rel~="sponsored"] > h1.text-base.font-semibold';
  const coverSelector = "div.flex.h-full.w-full.items-center.justify-center img[src]";
  const fanartSelector =
    'div.h-40.border-t.border-border > div.overflow-x-auto[draggable="true"] > div.flex-none > a[href] > img';
  const detailFields = new Map([
    ["発売日", "release_date"],
    ["メーカー", "maker"],
    ["レーベル", "label"],
    ["シリーズ", "series"],
    ["監督", "director"],
  ]);
  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  function isCloudflareChallenge() {
    return /just a moment|attention required|checking your browser|verify you are human|请稍候|安全验证/i.test(document.title)
      || Boolean(document.querySelector(
        "#challenge-running, #challenge-form, #cf-wrapper, .cf-browser-verification, .cf-turnstile, iframe[src*='challenges.cloudflare.com']"
      ));
  }

  function storeTask(task) {
    sessionStorage.setItem(taskKey, JSON.stringify(task));
  }

  async function waitForVerification(task) {
    while (Date.now() < task.deadline) {
      if (!isCloudflareChallenge()) return true;
      if (!task.notified && task.requestId) {
        task.notified = true;
        storeTask(task);
        runtime.sendMessage({
          command: "notify-cloudflare-challenge",
          site: "avbase",
          phase: task.phase,
          serial: task.serial,
          merge_request_id: task.requestId,
        }).catch(() => {});
      }
      await wait(500);
    }
    return false;
  }

  function platformTabs() {
    const tabs = document.querySelectorAll('div.relative.min-w-0 [role="tab"][aria-label]');
    const entries = [];
    for (const tab of tabs) {
      const label = tab.getAttribute("aria-label")?.trim() || "";
      const match = /^(FANZA|DUGA|MGS(?:動画)?)\s+(.+)$/i.exec(label);
      if (!match) continue;

      const id = tab.querySelector("span.select-text")?.textContent.trim() || match[2];
      let group;
      switch (match[1].toUpperCase()) {
        case "FANZA":
          // 视频 CID 的数字尾段补零至至少五位，例如 1start00237。
          group = /\D0\d{4,}$/.test(id) ? "fanza_video_ids" : "fanza_dvd_ids";
          break;
        case "DUGA":
          group = "duga_ids";
          break;
        default:
          group = "mgs_ids";
      }
      entries.push({ tab, id, group });
    }
    return entries;
  }

  function imageUrl(image) {
    const url = image?.src || "";
    return /^https?:\/\//i.test(url) ? url : "";
  }

  function visibleCoverUrl() {
    const images = [...document.querySelectorAll(coverSelector)].filter(
      (image) => image.getClientRects().length > 0
    );
    return images.length === 1 ? imageUrl(images[0]) : "";
  }

  function readFanartUrls() {
    const urls = [...document.querySelectorAll(fanartSelector)]
      .map((image) => image.parentElement.href)
      .filter((url) => /^https?:\/\//i.test(url));
    return [...new Set(urls)];
  }

  function readSectionTexts(headingPattern, selector) {
    const heading = [...document.querySelectorAll("section.p-3 > div > h2")].find(
      (element) => headingPattern.test(element.textContent.trim())
    );
    const section = heading?.closest("section");
    if (!section) return [];

    const texts = [...section.querySelectorAll(selector)]
      .map((element) => element.textContent.trim())
      .filter(Boolean);
    return [...new Set(texts)];
  }

  function readWorkDetails(details) {
    for (const term of document.querySelectorAll("div.flex.flex-col > dt")) {
      const field = detailFields.get(term.textContent.trim());
      const definition = term.nextElementSibling;
      if (!field || details[field] || definition?.localName !== "dd") continue;

      const text = definition.textContent.trim();
      if (!text || /^[-—–－\s]+$/.test(text)) continue;
      if (field === "release_date") {
        if (!/^\d{4}[-/]\d{2}[-/]\d{2}$/.test(text)) continue;
        details.release_date = text.replaceAll("/", "-");
      } else {
        details[field] = text;
      }
    }
  }

  async function readTabCover(tab) {
    const isActive = () => tab.getAttribute("aria-selected") === "true";
    const wasActive = isActive();
    const oldCover = wasActive ? "" : visibleCoverUrl();
    if (!wasActive) {
      // Radix Tabs 在 mousedown 时切换，普通按钮则可能监听 click。
      tab.dispatchEvent(new MouseEvent("mousedown", { bubbles: true, cancelable: true }));
      if (!isActive()) tab.click();
    }

    const deadline = Date.now() + 2300;
    do {
      if (isActive()) {
        const panel = document.getElementById(tab.getAttribute("aria-controls") || "");
        const panelCover = !panel?.hidden && imageUrl(panel?.querySelector(coverSelector));
        if (panelCover) return panelCover;

        const visibleCover = visibleCoverUrl();
        if (visibleCover && visibleCover !== oldCover) return visibleCover;
      }
      await wait(100);
    } while (Date.now() < deadline);
    return "";
  }

  function reportResult(task, status, fields) {
    sessionStorage.removeItem(taskKey);
    const captureResult = result(status, task.serial, fields);
    if (!task.requestId) return;
    runtime.sendMessage({
      command: "send_crawler_result",
      web: "avbase",
      merge_request_id: task.requestId,
      capture_result: captureResult,
    }).catch((error) => {
      console.warn("DarkEye: AVBase 无法将采集结果发到扩展后台", error);
    });
  }

  async function captureWork(task, sourceId) {
    // 对象内的顺序就是封面的优先级。
    const ids = {
      fanza_video_ids: [],
      duga_ids: [],
      mgs_ids: [],
      fanza_dvd_ids: [],
    };
    const covers = Object.fromEntries(Object.keys(ids).map((group) => [group, []]));
    const discoveryDeadline = Math.min(Date.now() + 8000, task.deadline);
    const captureDeadline = Math.min(Date.now() + 18000, task.deadline);
    let jpTitle = "";
    let fanartUrls = [];
    let actressNames = [];
    let tags = [];
    const details = {};

    while (Date.now() < captureDeadline) {
      // 优先读取详情页初始平台的标题和剧照，兼容延迟渲染。
      jpTitle ||= document.querySelector(titleSelector)?.textContent.trim() || "";
      readWorkDetails(details);
      if (fanartUrls.length === 0) fanartUrls = readFanartUrls();
      if (actressNames.length === 0) {
        actressNames = readSectionTexts(
          /^出演者(?:\s*・\s*メモ)?$/,
          'a[href^="/talents/"] > span.truncate.font-medium'
        );
      }
      if (tags.length === 0) {
        tags = readSectionTexts(
          /^タグ\s*・\s*説明文$/,
          '.mt-3 > div.flex-wrap > a[href^="/tags/"]'
        );
      }
      const entry = platformTabs().find(({ id, group }) => !ids[group].includes(id));
      if (!entry) {
        if (Date.now() >= discoveryDeadline) break;
        await wait(250);
        continue;
      }

      ids[entry.group].push(entry.id);
      const cover = await readTabCover(entry.tab);
      if (cover) covers[entry.group].push(cover);
    }

    const coverUrlList = [...new Set(Object.values(covers).flat())];
    if (coverUrlList.length === 0) {
      console.warn("DarkEye: AVBase 详情页未找到平台封面", location.pathname);
    }
    if (isCloudflareChallenge()) {
      reportResult(task, statuses.AccessRequired, { sourceId });
      return;
    }
    if (Date.now() >= task.deadline) {
      reportResult(task, statuses.Timeout, { sourceId });
      return;
    }
    if (!jpTitle && !Object.values(ids).some((entries) => entries.length)) {
      reportResult(task, statuses.ParseError, { sourceId, detail: "avbase_missing_detail_dom" });
      return;
    }
    reportResult(task, statuses.Success, {
      sourceId,
      data: {
        ...ids,
        ...details,
        jp_title: jpTitle,
        actress_list: actressNames,
        tag_list: tags,
        cover_url_list: coverUrlList,
        fanart_url_list: fanartUrls,
      },
    });
  }

  function readWorkId(pathname) {
    try {
      const match = workPath.exec(decodeURIComponent(pathname));
      return match ? match[1] : "";
    } catch {
      return "";
    }
  }

  function hasEmptyResults() {
    return /見つかりません|該当する.*(?:ありません|なし)|no (?:results|works)|(?:作品|検索結果)\s*[（(]?\s*0\s*件/i
      .test(document.body?.textContent || "");
  }

  async function runTask(task) {
    if (!(await waitForVerification(task))) {
      reportResult(task, isCloudflareChallenge() ? statuses.AccessRequired : statuses.Timeout);
      return;
    }
    const expected = WorkCapture.normalizeId(task.serial);
    if (task.phase === "detail") {
      const sourceId = readWorkId(location.pathname);
      if (WorkCapture.normalizeId(sourceId) !== expected) {
        reportResult(task, statuses.InvalidData, { sourceId, detail: "avbase_detail_id_mismatch" });
        return;
      }
      await captureWork(task, sourceId);
      return;
    }

    // Navigation links such as /works/date and /works/recent precede the
    // asynchronously rendered results. Wait for the requested serial itself.
    const searchDeadline = Math.min(task.deadline, Date.now() + 10000);
    let matches;
    let hasWorks;
    do {
      const entries = new Map();
      for (const link of document.querySelectorAll('a[href*="/works/"]')) {
        let url;
        try {
          url = new URL(link.getAttribute("href"), location.origin);
        } catch {
          continue;
        }
        if (url.origin !== location.origin) continue;
        const id = readWorkId(url.pathname);
        if (!id || /^(date|recent)$/i.test(id)) continue;
        entries.set(decodeURIComponent(url.pathname).replace(/\/$/, ""), { id, url: url.href });
      }
      hasWorks = entries.size > 0;
      matches = [...entries.values()].filter(({ id }) => WorkCapture.normalizeId(id) === expected);
      if (matches.length || Date.now() >= searchDeadline) break;
      await wait(250);
      if (!(await waitForVerification(task))) {
        reportResult(task, isCloudflareChallenge() ? statuses.AccessRequired : statuses.Timeout);
        return;
      }
    } while (true);
    if (matches.length > 1) {
      reportResult(task, statuses.Ambiguous, { candidates: matches });
      return;
    }
    if (matches.length === 1) {
      const url = new URL(matches[0].url);
      storeTask({ ...task, phase: "detail", pathname: url.pathname });
      location.assign(url.href);
      return;
    }

    reportResult(task, hasWorks || hasEmptyResults() ? statuses.NotFound : statuses.ParseError);
  }

  let activeTask;

  function startTask(task) {
    activeTask = task;
    storeTask(task);
    runTask(task).catch((error) => {
      console.warn("DarkEye: AVBase 采集失败", error);
      reportResult(task, statuses.ParseError);
    });
  }

  const savedTask = sessionStorage.getItem(taskKey);
  if (savedTask) {
    try {
      const task = JSON.parse(savedTask);
      if (task.phase === "detail" || task.pathname === location.pathname) startTask(task);
    } catch (error) {
      sessionStorage.removeItem(taskKey);
      console.warn("DarkEye: AVBase 无法恢复采集任务", error);
    }
  }

  runtime.onMessage.addListener((message, _sender, sendResponse) => {
    if (message.command !== "avbase-dvdid") return;

    const serial = String(message.serial ?? "");
    if (!serial.trim() || !["/works", "/works/"].includes(location.pathname)) {
      sendResponse({ accepted: false });
      reportResult({ requestId: message.mergeRequestId, serial }, statuses.InvalidData);
      return;
    }

    sendResponse({ accepted: true });
    if (activeTask && activeTask.requestId === message.mergeRequestId) return;

    startTask({
      requestId: message.mergeRequestId,
      serial,
      phase: "search",
      pathname: location.pathname,
      deadline: Date.now() + 30000,
    });
  });

  if (!activeTask && ["/works", "/works/"].includes(location.pathname)) {
    runtime.sendMessage({ command: "avbase-ready" }).catch(() => {});
  }
})();
