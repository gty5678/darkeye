(() => {
  const runtime = (globalThis.browser || globalThis.chrome).runtime;
  const workPath = /^\/works\/(?:[^/:]+(?::|%3A))?([^/:]+)\/?$/i;
  const taskKey = "darkeye-avbase-cover-task";
  const coverSelector = "div.flex.h-full.w-full.items-center.justify-center img[src]";
  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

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

  function reportResult(requestId, data) {
    runtime.sendMessage({
      command: "send_crawler_result",
      web: "avbase",
      merge_request_id: requestId,
      data,
    }).catch((error) => {
      console.warn("DarkEye: AVBase 无法将封面结果发到扩展后台", error);
    });
  }

  async function captureWork(requestId) {
    // 对象内的顺序就是封面的优先级。
    const ids = {
      fanza_video_ids: [],
      duga_ids: [],
      mgs_ids: [],
      fanza_dvd_ids: [],
    };
    const covers = Object.fromEntries(Object.keys(ids).map((group) => [group, []]));
    const discoveryDeadline = Date.now() + 8000;
    const captureDeadline = Date.now() + 18000;

    while (Date.now() < captureDeadline) {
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
    console.log("DarkEye: AVBase 作品平台 ID", location.pathname, ids, coverUrlList);
    reportResult(requestId, { ...ids, cover_url_list: coverUrlList });
  }

  if (workPath.test(location.pathname)) {
    const savedTask = sessionStorage.getItem(taskKey);
    if (savedTask) {
      sessionStorage.removeItem(taskKey);
      try {
        const { requestId, pathname } = JSON.parse(savedTask);
        if (pathname === location.pathname && requestId) {
          captureWork(requestId).catch((error) => {
            console.warn("DarkEye: AVBase 详情页采集失败", error);
            reportResult(requestId, {});
          });
        }
      } catch (error) {
        console.warn("DarkEye: AVBase 无法恢复详情页采集任务", error);
      }
    }
  }

  runtime.onMessage.addListener((message, _sender, sendResponse) => {
    if (message.command !== "avbase-dvdid") return;

    const serial = String(message.serial || "").trim().toUpperCase();
    if (!serial || !["/works", "/works/"].includes(location.pathname)) {
      sendResponse({ found: false });
      if (message.mergeRequestId) reportResult(message.mergeRequestId, {});
      return;
    }

    const encodedSerial = encodeURIComponent(serial).toUpperCase();
    const links = document.querySelectorAll('a[href^="/works/"]');
    for (const link of links) {
      const url = new URL(link.getAttribute("href"), location.origin);
      // AVBase 作品路径既有 /works/品牌:番号，也有 /works/番号。
      const match = workPath.exec(url.pathname);
      if (url.origin === location.origin && match?.[1].toUpperCase() === encodedSerial) {
        if (message.mergeRequestId) {
          sessionStorage.setItem(taskKey, JSON.stringify({
            requestId: message.mergeRequestId,
            pathname: url.pathname,
          }));
        }
        sendResponse({ found: true });
        location.assign(url.href);
        return;
      }
    }

    console.info("DarkEye: AVBase 未找到匹配作品", message.serial);
    sendResponse({ found: false });
    if (message.mergeRequestId) reportResult(message.mergeRequestId, {});
  });
})();
