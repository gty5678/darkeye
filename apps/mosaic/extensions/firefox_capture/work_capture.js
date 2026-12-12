// Shared result protocol for work capture content scripts and background jobs.
globalThis.WorkCapture = (() => {
  const statuses = Object.freeze({
    Success: "Success",
    NotFound: "NotFound",
    Ambiguous: "Ambiguous",
    Timeout: "Timeout",
    AccessRequired: "AccessRequired",
    ParseError: "ParseError",
    InvalidData: "InvalidData",
  });

  function result(status, requestedId, { sourceId = null, data = null, candidates = [], detail = null } = {}) {
    if (status === statuses.Success && (!data || typeof data !== "object" ||
        Array.isArray(data) || !Object.keys(data).length)) {
      status = statuses.InvalidData;
    }
    const ok = status === statuses.Success;
    return { ok, status, requested_id: requestedId, source_id: sourceId,
      data: ok ? data : null, candidates, detail };
  }

  const normalizeId = (value) => String(value ?? "").trim().toUpperCase();

  // Existing JavDB/JavLibrary edition suffixes may be attached to a numeric ID.
  const withoutEdition = (id) => id.replace(/(\d)-?[VZ]$/, "$1");

  function matchId(requestedId, sourceId) {
    const requested = normalizeId(requestedId);
    const source = normalizeId(sourceId);
    if (!requested || !source) return null;
    if (requested === source) return "exact";
    return withoutEdition(requested) === source || requested === withoutEdition(source)
      ? "equivalent" : null;
  }

  function selectWork(requestedId, entries) {
    const requested = normalizeId(requestedId);
    if (!requested) return { status: statuses.InvalidData };
    const usable = [...new Map(entries.filter(({ id, url }) => id && url)
      .map((entry) => [JSON.stringify([normalizeId(entry.id), entry.url]), entry])).values()];
    const exact = usable.filter(({ id }) => matchId(requested, id) === "exact");
    const equivalent = usable.filter(({ id }) => matchId(requested, id) === "equivalent");
    const matches = exact.length ? exact : equivalent;
    if (matches.length === 1) return { target: matches[0] };
    const candidates = matches.length ? matches : usable.filter(({ id }) => {
      const source = withoutEdition(normalizeId(id));
      const search = withoutEdition(requested);
      return source.startsWith(search) || search.startsWith(source);
    });
    return { status: candidates.length ? statuses.Ambiguous : statuses.NotFound, candidates };
  }

  function fromMessage(message, requestedId) {
    const reported = message.capture_result;
    if (reported && Object.hasOwn(statuses, reported.status)) {
      return result(reported.status, requestedId, {
        sourceId: reported.source_id, data: reported.data, candidates: reported.candidates,
        detail: reported.detail,
      });
    }

    // Bridge work adapters using the earlier message shape.
    const data = message.data || {};
    if ((message.result === true || (message.web === "avbase" && message.result === undefined))
        && Object.keys(data).length) {
      const sourceId = data.id || null;
      if (["javdb", "javlib"].includes(message.web) && !matchId(requestedId, sourceId)) {
        return result(statuses.InvalidData, requestedId, { sourceId });
      }
      return result(statuses.Success, requestedId, { sourceId, data });
    }
    const detail = data.darkeye_error || null;
    const status = detail === "cloudflare_timeout" ? statuses.Timeout
      : message.result === false && !detail ? statuses.NotFound : statuses.ParseError;
    return result(status, requestedId, { detail });
  }

  return { statuses, result, normalizeId, matchId, selectWork, fromMessage };
})();
