//javdb的站点有一个问题，就是图片有水印，作为封面无法使用。
//优点就是资源比较全，有javlib没有的一些资源。

// JavDB 站点：dvdid 搜索、解析、自动续跑
(function () {
    if (!window.location.href.includes("javdb.com")) return;

    const CF_NOTIFY_KEY = "darkeye_javdb_cf_desktop_notified";
    const JAVDB_WAIT_MS = 2000;
    /** Cloudflare 可要求人工验证；最多等待 8 分钟且不刷新页面，以免打断验证。 */
    const JAVDB_WAIT_MAX_ATTEMPTS = 240;
    /** 非 CF 时等待 .video-detail 的最大轮次（约 16s） */
    const JAVDB_DETAIL_SKELETON_MAX = 8;

    const javdbWait = { timer: null, kind: null, attempts: 0 };

    const { statuses, result, matchId, selectWork } = WorkCapture;
    const runtime = (globalThis.browser || globalThis.chrome).runtime;
    const selectedIdKey = "darkeye_javdb_selected_id";

    function attachMergeRequestId(payload) {
        const mid = sessionStorage.getItem("darkeye_merge_request_id");
        if (mid) payload.merge_request_id = mid;
        return payload;
    }

    function isJavdbSearchPageUrl() {
        try {
            const u = new URL(window.location.href);
            if (!/javdb\.com$/i.test(u.hostname)) return false;
            return (
                (u.pathname || "").includes("search") &&
                u.searchParams.has("q")
            );
        } catch (e) {
            return false;
        }
    }

    function isJavdbCloudflarePage() {
        const t = document.title || "";
        if (t.includes("Just a moment") || t.includes("Attention Required")) {
            return true;
        }
        if (document.querySelector("#challenge-running")) return true;
        if (document.querySelector("#cf-wrapper")) return true;
        if (document.querySelector(".cf-browser-verification")) return true;
        if (document.querySelector("body.cf-error-details")) return true;
        if (document.querySelector("#challenge-form")) return true;
        if (document.querySelector(".cf-turnstile")) return true;
        if (document.querySelector("iframe[src*='challenges.cloudflare.com']")) return true;
        return false;
    }

    function clearJavdbCfDesktopNotifyDedupe() {
        sessionStorage.removeItem(CF_NOTIFY_KEY);
    }

    /** 每个 phase（search/detail）只通知桌面一次，避免轮询重复弹窗 */
    function notifyCloudflareChallengeIfNeeded(phase) {
        const raw = sessionStorage.getItem(CF_NOTIFY_KEY) || "";
        const seen = raw.split(",").filter(Boolean);
        if (seen.indexOf(phase) >= 0) return;
        seen.push(phase);
        sessionStorage.setItem(CF_NOTIFY_KEY, seen.join(","));
        const payload = {
            command: "notify-cloudflare-challenge",
            site: "javdb",
            phase: phase,
            serial: sessionStorage.getItem("id") || "",
            merge_request_id: sessionStorage.getItem("darkeye_merge_request_id") || "",
        };
        runtime.sendMessage(attachMergeRequestId(payload)).catch(() => {});
    }

    function stopJavdbWait() {
        if (javdbWait.timer !== null) {
            clearInterval(javdbWait.timer);
            javdbWait.timer = null;
        }
        javdbWait.kind = null;
        javdbWait.attempts = 0;
    }

    function report(status, fields) {
        stopJavdbWait();
        sessionStorage.setItem("darkeye_auto_parse", "false");
        sessionStorage.removeItem(selectedIdKey);
        runtime.sendMessage(attachMergeRequestId({
            command: "send_crawler_result",
            web: "javdb",
            capture_result: result(status, sessionStorage.getItem("id"), fields),
        })).catch(() => {});
    }

    function runParser(parser) {
        try {
            parser();
        } catch (error) {
            console.warn("DarkEye: JavDB 采集失败", error);
            report(statuses.ParseError);
        }
    }

    function detailId(detail) {
        if (!detail) return "";
        for (const block of detail.querySelectorAll(".movie-panel-info .panel-block, .video-meta-panel .panel-block")) {
            const label = block.querySelector("strong")?.textContent.trim() || "";
            if (/^(?:番號|番号|ID|Code)\s*[:：]?$/i.test(label)) {
                const value = block.querySelector(".value")?.textContent.trim();
                if (value) return value;
            }
        }
        return detail.querySelector("h2.title.is-4 strong:not(.current-title):not(.origin-title)")?.textContent.trim() || "";
    }

    function runJavdbWaitTick() {
        if (!javdbWait.kind) return;
        javdbWait.attempts += 1;
        const kind = javdbWait.kind;

        if (isJavdbCloudflarePage()) {
            notifyCloudflareChallengeIfNeeded(kind);
            if (javdbWait.attempts >= JAVDB_WAIT_MAX_ATTEMPTS) report(statuses.AccessRequired);
            return;
        }
        if (kind === "search") {
            runParser(search_javdb);
        } else if (detailId(document.querySelector(".video-detail"))) {
            stopJavdbWait();
            runParser(parse_data_javdb);
        } else if (javdbWait.attempts >= JAVDB_DETAIL_SKELETON_MAX) {
            report(statuses.ParseError, { detail: document.querySelector(".video-detail")
                ? "javdb_missing_detail_id" : "javdb_no_detail_dom" });
        }
    }

    function startJavdbWait(kind) {
        if (javdbWait.timer !== null) return;
        javdbWait.kind = kind;
        javdbWait.attempts = 0;
        javdbWait.timer = setInterval(runJavdbWaitTick, JAVDB_WAIT_MS);
    }

    runtime.onMessage.addListener((message, sender, sendResponse) => {
        if (message.command === "javdb-dvdid") {
            clearJavdbCfDesktopNotifyDedupe();
            stopJavdbWait();
            sessionStorage.setItem("darkeye_auto_parse", "true");
            sessionStorage.setItem("id", message.serial);
            if (message.mergeRequestId) {
                sessionStorage.setItem(
                    "darkeye_merge_request_id",
                    message.mergeRequestId
                );
            } else {
                sessionStorage.removeItem("darkeye_merge_request_id");
            }
            sessionStorage.removeItem(selectedIdKey);
            runParser(search_javdb);
        }
    });

    function search_javdb() {
        //先解析多个结果，然后根据番号选择，找到目标页面，然后跳转后详细解析
        console.log("开始搜索javdb");
        if (isJavdbCloudflarePage()) {
            notifyCloudflareChallengeIfNeeded("search");
            sessionStorage.setItem("darkeye_auto_parse", "true");
            startJavdbWait("search");
            return;
        }
        const requestedId = sessionStorage.getItem("id");
        if (!requestedId?.trim()) {
            report(statuses.InvalidData);
            return;
        }
        const videos = [...document.querySelectorAll("div.item")].filter(
            (card) => card.closest(".movie-list") || card.querySelector(".video-title")
        );
        if (!videos.length) {
            const empty = /沒有.*結果|没有.*结果|無.*結果|无.*结果|no (?:results|movies)|見つかりません/i
                .test(document.body?.textContent || "");
            if (!empty && javdbWait.attempts < JAVDB_DETAIL_SKELETON_MAX) {
                startJavdbWait("search");
                return;
            }
            report(empty ? statuses.NotFound : statuses.ParseError);
            return;
        }
        stopJavdbWait();
        const results = Array.from(videos).map((video) => {
            const idDiv = video.querySelector(".video-title strong");
            const titleContainer = video.querySelector(".video-title");
            const link = video.querySelector("a.box");

            let titleText = "";
            if (titleContainer) {
                const clone = titleContainer.cloneNode(true);
                const strongEl = clone.querySelector("strong");
                if (strongEl) strongEl.remove();
                titleText = clone.textContent.trim();
            }

            const href = link?.getAttribute("href") || "";
            const url = href ? new URL(href, window.location.href) : null;
            const isDetail = /^(?:www\.)?javdb\.com$/i.test(url?.hostname ?? "") && /^\/v\/[^/]+\/?$/.test(url.pathname);

            return {
                id: idDiv ? idDiv.textContent.trim() : "",
                title: titleText,
                url: isDetail && /^https?:$/.test(url.protocol) ? url.href : "",
            };
        });
        if (results.some(({ id, url }) => !id || !url)) {
            report(statuses.ParseError, { detail: "javdb_invalid_search_card" });
            return;
        }
        const { target, status, candidates } = selectWork(requestedId, results);
        if (!target) {
            report(status, { candidates });
            return;
        }
        sessionStorage.setItem(selectedIdKey, target.id);
        sessionStorage.setItem("darkeye_auto_parse", "true");
        window.location.href = target.url;
    }

    function parse_data_javdb() {
        // 这个是解析 JavDB 详细页
        if (window.location.href.includes("javdb.com")) {
            const videoDetail = document.querySelector(".video-detail");
            if (!videoDetail || isJavdbCloudflarePage()) {
                if (isJavdbCloudflarePage()) {
                    console.log(
                        "DarkEye: javdb 详情页 Cloudflare，轮询等待 .video-detail..."
                    );
                    notifyCloudflareChallengeIfNeeded("detail");
                } else {
                    console.log("DarkEye: javdb 详情页等待 .video-detail...");
                }
                sessionStorage.setItem("darkeye_auto_parse", "true");
                startJavdbWait("detail");
                return;
            }

            const data = {};

            const panelBlocks = videoDetail.querySelectorAll(
                ".movie-panel-info .panel-block, .video-meta-panel .panel-block"
            );
            const getPanelValue = (labelText) => {
                for (const block of panelBlocks) {
                    const strongEl = block.querySelector("strong");
                    if (!strongEl) continue;
                    if (strongEl.textContent.trim().startsWith(labelText)) {
                        const val = block.querySelector(".value");
                        return val ? val.textContent.trim() : "";
                    }
                }
                return "";
            };

            const sourceId = detailId(videoDetail);
            const selectedId = sessionStorage.getItem(selectedIdKey);
            if (!sourceId) {
                startJavdbWait("detail");
                return;
            }
            if (!matchId(sessionStorage.getItem("id"), sourceId) ||
                (selectedId && !matchId(selectedId, sourceId))) {
                report(statuses.InvalidData, { sourceId, detail: "javdb_detail_id_mismatch" });
                return;
            }
            data.id = sourceId;

            // 标题：优先当前显示标题（中文），否则用原始标题（日文）
            const currentTitleEl = videoDetail.querySelector(
                "h2.title strong.current-title"
            );
            const originTitleEl = videoDetail.querySelector(
                "h2.title .origin-title"
            );
            if (currentTitleEl) {
                data.title = currentTitleEl.textContent.trim();
            } else if (originTitleEl) {
                data.title = originTitleEl.textContent.trim();
            } else {
                data.title = "";
            }
            console.log("标题: " + data.title);

            data.release_date = getPanelValue("日期:");
            const lengthRaw = getPanelValue("時長:");
            const lengthMatch = lengthRaw.match(/\d+/);
            data.length = lengthMatch ? lengthMatch[0] : "0";
            data.director = getPanelValue("導演:") || "----";
            data.maker = getPanelValue("片商:") || "----";
            data.label = getPanelValue("發行:") || "----";
            data.series = getPanelValue("系列:") || "----";

            // 类别
            const genreBlock = Array.from(panelBlocks).find((block) => {
                const strongEl = block.querySelector("strong");
                return strongEl && strongEl.textContent.trim().startsWith("類別:");
            });
            if (genreBlock) {
                const genreLinks = genreBlock.querySelectorAll(".value a");
                data.genre = Array.from(genreLinks).map((el) =>
                    el.textContent.trim()
                );
            } else {
                data.genre = [];
            }

            // 演员：按 strong.symbol.female / strong.symbol.male 区分女优与男优
            const castBlock = Array.from(panelBlocks).find((block) => {
                const strongEl = block.querySelector("strong");
                return strongEl && strongEl.textContent.trim().startsWith("演員:");
            });
            data.actress = [];
            data.actor = [];
            data.unclassified_cast = [];
            if (castBlock) {
                const valueEl = castBlock.querySelector(".value");
                if (valueEl) {
                    const links = valueEl.querySelectorAll("a");
                    for (const a of links) {
                        const name = a.textContent.trim();
                        if (!name) continue;
                        const next = a.nextElementSibling;
                        if (next?.matches(".symbol.female:not(.male)")) {
                            data.actress.push(name);
                        } else if (next?.matches(".symbol.male:not(.female)")) {
                            data.actor.push(name);
                        } else {
                            data.unclassified_cast.push(name);
                        }
                    }
                }
            }

            const previewTileRoot =
                videoDetail.querySelector("div.tile-images.preview-images") ||
                document.querySelector("div.tile-images.preview-images");
            data.fanart = previewTileRoot
                ? Array.from(
                      previewTileRoot.querySelectorAll("a.tile-item[href]")
                  )
                      .map((a) => (a.getAttribute("href") || "").trim())
                      .filter((h) => h && !h.startsWith("#"))
                : [];

            // 封面，这个不要封面，有水印，宁可空也不要水印
            const imgElement = videoDetail.querySelector(".video-cover");
            data.cover = imgElement ? imgElement.src : "";

            clearJavdbCfDesktopNotifyDedupe();
            report(statuses.Success, { sourceId, data });
        }
    }

    if (sessionStorage.getItem("darkeye_auto_parse") === "true") {
        sessionStorage.removeItem("darkeye_auto_parse");
        if (isJavdbSearchPageUrl()) {
            setTimeout(() => {
                console.log(
                    "DarkEye: 检测到自动任务（搜索页），继续 search_javdb..."
                );
                runParser(search_javdb);
            }, 500);
        } else {
            setTimeout(() => {
                console.log("DarkEye: 检测到自动跳转任务，开始解析...");
                runParser(parse_data_javdb);
            }, 1000);
        }
    }
})();
