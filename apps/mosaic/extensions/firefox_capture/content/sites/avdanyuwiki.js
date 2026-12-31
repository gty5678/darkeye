// avdanyuwiki：搜索结果页卡片解析；两次查询：convert_fanza 小写形（如 ipx00787）→ 输入番号纯大写
(function () {
    if (!/\.?avdanyuwiki\.com$/i.test(window.location.hostname)) {
        return;
    }

    const { statuses, result } = WorkCapture;
    const SEARCH_PREFIX = "https://avdanyuwiki.com/?s=";
    const CF_NOTIFY_KEY = "darkeye_avdan_cf_desktop_notified";
    const AVDAN_WAIT_MS = 2000;
    /** Cloudflare 验证可能需要人工处理：持续等待，不回传失败，避免后台关闭标签。 */

    const avdanWait = { timer: null, attempts: 0 };

    /** 与 ``utils.serial_number.convert_fanza`` / background.js 一致 */
    function convertFanza(serial_number) {
        let converted_code = String(serial_number)
            .toLowerCase()
            .replace(/-/g, "00");
        const halfCoverPrefixes = [
            "start",
            "stars",
            "star",
            "sdde",
            "kmhrs",
        ];
        const fullCoverPrefixes = [
            "namh",
            "dldss",
            "fns",
            "fsdss",
            "boko",
            "sdam",
            "hawa",
            "moon",
            "mogi",
            "nhdtb",
        ];
        if (halfCoverPrefixes.some((p) => converted_code.startsWith(p))) {
            converted_code = "1" + converted_code;
        }
        if (fullCoverPrefixes.some((p) => converted_code.startsWith(p))) {
            converted_code = "1" + converted_code;
        }
        if (converted_code.startsWith("knmb")) {
            converted_code = "h_491" + converted_code;
        }
        if (converted_code.startsWith("isrd")) {
            converted_code = "24" + converted_code;
        }
        return converted_code;
    }

    function isSearchPageUrl(href) {
        try {
            const u = new URL(href, window.location.origin);
            return u.searchParams.has("s");
        } catch (e) {
            return false;
        }
    }

    function fieldsOf(card) {
        const text = (card.innerText || card.textContent || "").replace(/\u00a0/g, " ");
        const labels = [...text.matchAll(/(出演AV男優|出演男優|出演者?|監督|配信開始日|商品発売日|収録時間|シリーズ|メーカー品番|メーカー|レーベル|ジャンル|配信品番|品番)\s*[：:]/g)];
        const fields = new Map();
        for (const [i, match] of labels.entries()) {
            const raw = text.slice(match.index + match[0].length, labels[i + 1]?.index)
                .split("リンク先削除報告")[0].trim();
            const value = (match[1] === "出演AV男優" ? raw.split(/\r?\n/)[0] : raw).replace(/\s+/g, " ");
            if (value && !/^[-—–－\s]+$/.test(value)) fields.set(match[1], value);
        }
        return fields;
    }

    function findEntryArticle() {
        const serial = sessionStorage.getItem("id") || "";
        const expected = [serial.toLowerCase(), convertFanza(serial)];
        const cards = new Set([...document.querySelectorAll("article, .entry-card, .e-card")]
            .filter(card => !card.querySelector("article, .entry-card, .e-card")));
        // Some search layouts wrap the heading and metadata in an ordinary div.
        for (const heading of document.querySelectorAll("h2")) {
            for (let el = heading.parentElement; el && el !== document.body; el = el.parentElement) {
                if (el.querySelectorAll("h2").length > 1) break;
                if (/品番\s*[：:]/.test(el.textContent)) {
                    if (![...cards].some(card => card.contains(el) || el.contains(card))) cards.add(el);
                    break;
                }
            }
        }
        const matches = [];
        const unidentified = [];
        for (const card of cards) {
            const fields = fieldsOf(card);
            const ids = ["メーカー品番", "配信品番", "品番"].map(key =>
                fields.get(key)?.match(/^[a-z0-9_-]+/i)?.[0].toLowerCase()).filter(Boolean);
            if (!fields.has("出演男優") && !fields.has("出演AV男優") &&
                !fields.has("配信開始日") && !fields.has("商品発売日") && !fields.has("収録時間")) continue;
            if (ids.some(id => expected.includes(id))) matches.push(card);
            else if (!ids.length && card.matches(".entry-card, .e-card")) unidentified.push(card);
        }
        if (matches.length) return matches.length === 1 ? matches[0] : null;
        return cards.size === 1 && unidentified.length === 1 ? unidentified[0] : null;
    }

    function parseArticle(article) {
        const fields = fieldsOf(article);
        const get = key => fields.get(key) || "";
        const names = value => value.replace(/（[^）]*）|\([^)]*\)/g, "")
            .split(/[,、\s.]+/).filter(Boolean);
        const date = get("配信開始日") || get("商品発売日");
        const image = article.querySelector("img");
        const cover = image?.getAttribute("data-src") || image?.getAttribute("src") || "";
        const actorLinks = [...article.querySelectorAll('a[href*="/tag/"]')]
            .map(link => link.textContent.trim()).filter(Boolean);
        return {
            id: sessionStorage.getItem("id") || "",
            director: get("監督"),
            release_date: date.match(/^\d{4}[/-]\d{2}[/-]\d{2}/)?.[0].replaceAll("/", "-") || "",
            actor_list: get("出演男優") ? names(get("出演男優")) : actorLinks.length && get("出演AV男優") ? actorLinks : names(get("出演AV男優")),
            actress_list: names(get("出演者") || get("出演")),
            cover: /^https?:\/\//i.test(cover) ? cover : "",
            tag_list: get("ジャンル").split(/\s+/).filter(Boolean),
            maker: get("メーカー"),
            series: get("シリーズ"),
            label: get("レーベル"),
            runtime: get("収録時間").match(/(\d+)\s*(?:分|min\b)/i)?.[1] || "",
        };
    }

    function attachMergeRequestId(payload) {
        const mid = sessionStorage.getItem("darkeye_merge_request_id");
        if (mid) payload.merge_request_id = mid;
        return payload;
    }

    function sendRuntimeMessage(payload) {
        const api = typeof browser !== "undefined" ? browser : chrome;
        const ret = api.runtime.sendMessage(payload);
        if (ret && typeof ret.catch === "function") {
            ret.catch(() => {});
        }
    }

    function isAvdanyuwikiCloudflarePage() {
        const t = document.title || "";
        if (
            t.includes("Just a moment") ||
            t.includes("Attention Required") ||
            t.includes("请稍候")
        ) {
            return true;
        }
        if (document.querySelector("#challenge-running")) return true;
        if (document.querySelector("#cf-wrapper")) return true;
        if (document.querySelector(".cf-browser-verification")) return true;
        if (document.querySelector("body.cf-error-details")) return true;
        if (document.querySelector("#challenge-form")) return true;
        if (document.querySelector(".cf-turnstile")) return true;
        if (document.querySelector('iframe[src*="challenges.cloudflare.com"]')) {
            return true;
        }
        return false;
    }

    function clearAvdanCfDesktopNotifyDedupe() {
        sessionStorage.removeItem(CF_NOTIFY_KEY);
    }

    /** 本轮任务遇到 Cloudflare 时只通知桌面一次，避免轮询重复弹窗 */
    function notifyCloudflareChallengeIfNeeded() {
        if (sessionStorage.getItem(CF_NOTIFY_KEY) === "1") return;
        sessionStorage.setItem(CF_NOTIFY_KEY, "1");
        const payload = {
            command: "notify-cloudflare-challenge",
            site: "avdanyuwiki",
            phase: "search",
            serial: sessionStorage.getItem("id") || "",
            merge_request_id:
                sessionStorage.getItem("darkeye_merge_request_id") || "",
        };
        sendRuntimeMessage(attachMergeRequestId(payload));
    }

    function stopAvdanWait() {
        if (avdanWait.timer !== null) {
            clearInterval(avdanWait.timer);
            avdanWait.timer = null;
        }
    }

    function runAvdanWaitTick() {
        const article = findEntryArticle();
        if (article) {
            stopAvdanWait();
            succeedCrawl(parseArticle(article));
            return;
        }

        if (isAvdanyuwikiCloudflarePage()) {
            notifyCloudflareChallengeIfNeeded();
            return;
        }

        stopAvdanWait();
        tryAvdanyuwikiSearch();
    }

    function startAvdanWait() {
        if (avdanWait.timer !== null) return;
        avdanWait.timer = setInterval(runAvdanWaitTick, AVDAN_WAIT_MS);
    }

    function sendResult(status, data) {
        sessionStorage.setItem("darkeye_auto_parse", "false");
        const payload = attachMergeRequestId({
            command: "send_crawler_result",
            web: "avdanyuwiki",
            capture_result: result(status, sessionStorage.getItem("id"), { data }),
        });
        console.log("DarkEye avdanyuwiki:", payload);
        sendRuntimeMessage(payload);
    }

    function failCrawl() {
        stopAvdanWait();
        sessionStorage.removeItem("darkeye_avdan_phase");
        sendResult(statuses.NotFound);
    }

    function succeedCrawl(data) {
        stopAvdanWait();
        sessionStorage.removeItem("darkeye_avdan_phase");
        sendResult(statuses.Success, data);
    }

    function tryAvdanyuwikiSearch() {
        const href = window.location.href;
        const serial = (sessionStorage.getItem("id") || "").trim();
        if (!serial || !isSearchPageUrl(href)) {
            return false;
        }

        const article = findEntryArticle();
        if (article) {
            succeedCrawl(parseArticle(article));
            return true;
        }

        if (isAvdanyuwikiCloudflarePage()) {
            notifyCloudflareChallengeIfNeeded();
            startAvdanWait();
            return true;
        }

        if (avdanWait.attempts++ < 3) {
            startAvdanWait();
            return true;
        }
        const phase = sessionStorage.getItem("darkeye_avdan_phase") || "0";
        if (phase === "0") {
            const fanzaQ = convertFanza(serial);
            const upperQ = serial.toUpperCase();
            if (fanzaQ === upperQ) {
                failCrawl();
                return false;
            }
            sessionStorage.setItem("darkeye_avdan_phase", "1");
            sessionStorage.setItem("darkeye_avdan_resume", "true");
            window.location.href = SEARCH_PREFIX + encodeURIComponent(upperQ);
            return true;
        }

        failCrawl();
        return false;
    }

    browser.runtime.onMessage.addListener((message) => {
        if (message.command === "avdanyuwiki-dvdid") {
            avdanWait.attempts = 0;
            clearAvdanCfDesktopNotifyDedupe();
            stopAvdanWait();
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
            sessionStorage.removeItem("darkeye_avdan_phase");
            tryAvdanyuwikiSearch();
        }
    });

    // Start as soon as the DOM is available, even if images or ads are stalled.
    sendRuntimeMessage({ command: "avdanyuwiki-ready" });

    if (sessionStorage.getItem("darkeye_avdan_resume") === "true") {
        sessionStorage.removeItem("darkeye_avdan_resume");
        setTimeout(() => {
            console.log("DarkEye: avdanyuwiki 第二次查询（纯大写番号）加载，继续解析…");
            tryAvdanyuwikiSearch();
        }, 800);
    } else if (sessionStorage.getItem("darkeye_auto_parse") === "true") {
        setTimeout(() => {
            console.log("DarkEye: avdanyuwiki 验证页面已重新加载，继续等待或解析…");
            tryAvdanyuwikiSearch();
        }, 800);
    }
})();
