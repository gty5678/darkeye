const imageHeaderLimit = 256 * 1024;

function imageHeaderDimensions(bytes) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const length = bytes.length;
  const tag = (offset, value) =>
    offset + value.length <= length &&
    [...value].every((character, index) => bytes[offset + index] === character.charCodeAt(0));

  if (length >= 24 && view.getUint32(0) === 0x89504e47 &&
      view.getUint32(4) === 0x0d0a1a0a && tag(12, "IHDR")) {
    return [view.getUint32(16), view.getUint32(20)];
  }
  if (length >= 10 && (tag(0, "GIF87a") || tag(0, "GIF89a"))) {
    return [view.getUint16(6, true), view.getUint16(8, true)];
  }
  if (length >= 26 && tag(0, "BM")) {
    const headerSize = view.getUint32(14, true);
    if (headerSize === 12) return [view.getUint16(18, true), view.getUint16(20, true)];
    if (headerSize >= 40) return [view.getInt32(18, true), Math.abs(view.getInt32(22, true))];
  }
  if (tag(0, "RIFF") && tag(8, "WEBP")) {
    if (length >= 30 && tag(12, "VP8X")) {
      const uint24 = (offset) => bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16);
      return [uint24(24) + 1, uint24(27) + 1];
    }
    if (length >= 30 && tag(12, "VP8 ") && bytes[23] === 0x9d &&
        bytes[24] === 1 && bytes[25] === 0x2a) {
      return [view.getUint16(26, true) & 0x3fff, view.getUint16(28, true) & 0x3fff];
    }
    if (length >= 25 && tag(12, "VP8L") && bytes[20] === 0x2f) {
      const dimensions = view.getUint32(21, true);
      return [(dimensions & 0x3fff) + 1, ((dimensions >>> 14) & 0x3fff) + 1];
    }
  }
  if (bytes[0] === 0xff && bytes[1] === 0xd8) {
    let offset = 2;
    while (offset < length && bytes[offset++] === 0xff) {
      while (bytes[offset] === 0xff) offset++;
      const marker = bytes[offset++];
      if (marker === 0xda || marker === 0xd9 || offset + 2 > length) break;
      if (marker === 0x01 || (marker >= 0xd0 && marker <= 0xd7)) continue;
      const segmentLength = view.getUint16(offset);
      if (segmentLength < 2) break;
      if (marker >= 0xc0 && marker <= 0xcf && ![0xc4, 0xc8, 0xcc].includes(marker)) {
        if (segmentLength >= 8 && offset + 7 <= length) {
          return [view.getUint16(offset + 5), view.getUint16(offset + 3)];
        }
        break;
      }
      offset += segmentLength;
    }
  }
  return null;
}

async function fetchImageDimensions(url) {
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), 15000);
  try {
    const response = await fetch(url, {
      credentials: "omit",
      cache: "no-store",
      headers: { Range: "bytes=0-" + (imageHeaderLimit - 1) },
      signal: controller.signal,
    });
    if (!response.ok) throw new Error("HTTP " + response.status);
    if (response.status === 206 && !/^bytes 0-/i.test(response.headers.get("Content-Range") || "")) {
      throw new Error("图片响应未从文件开头开始");
    }
    if (!response.body) throw new Error("无法读取图片数据");

    const reader = response.body.getReader();
    const header = new Uint8Array(imageHeaderLimit);
    let length = 0;
    while (length < header.length) {
      const { done, value } = await reader.read();
      if (done) break;
      const chunk = value.subarray(0, header.length - length);
      header.set(chunk, length);
      length += chunk.length;
      const dimensions = imageHeaderDimensions(header.subarray(0, length));
      if (dimensions && dimensions.every((edge) => edge > 0 && edge <= 0x7fffffff)) {
        return dimensions;
      }
    }
    throw new Error("无法从图片开头读取宽高");
  } finally {
    clearTimeout(timeout);
    controller.abort();
  }
}

async function reportImageDimensions(serverUrl, url, request_id) {
  let result;
  try {
    const [width, height] = await fetchImageDimensions(url);
    result = { request_id, ok: true, width, height };
  } catch (error) {
    result = { request_id, ok: false, error: String(error) };
  }
  await fetch(serverUrl + "/api/v1/image-dimensions-result", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(result),
  });
}
