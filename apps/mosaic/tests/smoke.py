"""Exercise the Mosaic wire protocol against the C++ executable."""
import base64
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, closing
from http.client import HTTPConnection
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
from threading import Thread
import time

HOST = "127.0.0.1"
PORT = None


def call(method, path, document=None, *, body=None, headers=None):
    headers = dict(headers or {})
    if document is not None:
        body = json.dumps(document, separators=(",", ":")).encode()
        headers["Content-Type"] = "application/json"
    with closing(HTTPConnection(HOST, PORT, timeout=40)) as connection:
        connection.request(method, path, body=body, headers=headers)
        response = connection.getresponse()
        return response.status, dict(response.getheaders()), response.read()


def api(method, path, document=None, expected=200):
    status, _, body = call(method, "/api/v1/" + path, document)
    assert status == expected, (path, status, body[:300])
    return json.loads(body)


def subscribe(stack):
    connection = stack.enter_context(closing(HTTPConnection(HOST, PORT, timeout=10)))
    connection.request("GET", "/events")
    stream = stack.enter_context(closing(connection.getresponse()))
    assert stream.status == 200
    assert stream.getheader("Content-Type").startswith("text/event-stream")
    return stream


def read_event(stream):
    while line := stream.readline():
        if line.startswith(b"data: "):
            return json.loads(line[6:])
    raise AssertionError("SSE connection closed")


class Upstream(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        if self.path == "/desktop/api/v1/cloudflare-challenge-notify":
            assert json.loads(body) == {
                "url": "https://example.test/challenge", "site": "javtxt",
                "phase": "detail", "serial": "TEST-001", "merge_request_id": "request-123",
            }
            reply = b'{"status":"success","message":"notified"}'
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(reply)))
            self.end_headers()
            self.wfile.write(reply)
            return
        assert self.path == "/desktop/api/v1/check_existence?q=a%2Bb"
        assert self.headers["X-Business"] == "demo"
        assert self.headers.get("X-Hop") is None
        reply = b"answer:" + body
        self.send_response(418)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(reply)))
        self.send_header("X-Upstream", "preserved")
        self.end_headers()
        self.wfile.write(reply)

    def log_message(self, *args):
        pass


def exercise(upstream):
    assert api("GET", "health") == {"status": "ok", "service": "Mosaic Bridge"}
    assert api("GET", "exist") == {"ok": True, "extension_connected": False}
    assert api("GET", "work/%E3%80%80", expected=400) == {"detail": "serial_number required"}
    assert api("GET", "work/TEST-001", expected=503)["detail"].startswith("no browser")
    assert not api("POST", "image", {"url": "https://example.test/image"})["success"]
    assert api("POST", "image-dimensions", {"url": "file:///cover.jpg"}, expected=400)
    assert api("POST", "image-dimensions", {"url": "https://example.test/image"}, expected=503)
    assert api("POST", "navigate", {"url": "https://example.test"})["count"] == 0
    assert api("POST", "work-merge-result", {}, expected=422)["detail"] == [
        {"type": "missing", "loc": ["body", field], "msg": "Field required", "input": {}}
        for field in ("request_id", "ok")
    ]
    assert api("POST", "work-merge-result", {"request_id": "unknown", "ok": "true"}) == {"status": "ignored"}
    status, _, schema = call("GET", "/openapi.json")
    assert status == 200
    assert {"/events", "/api/v1/image-dimensions", "/api/v1/image-dimensions-result"} <= json.loads(schema)["paths"].keys()

    status, headers, _ = call("OPTIONS", "/api/v1/image", headers={
        "Origin": "chrome-extension://example",
        "Access-Control-Request-Method": "POST",
        "Access-Control-Request-Headers": "content-type",
    })
    assert status == 200 and headers["Access-Control-Allow-Origin"] == "chrome-extension://example"

    with ExitStack() as stack, ThreadPoolExecutor() as pool:
        first, second = subscribe(stack), subscribe(stack)
        assert api("GET", "exist") == {"ok": True, "extension_connected": True}
        assert api("POST", "navigate", {"url": "https://example.test", "context": {"test": True}})["count"] == 2
        assert read_event(first) == read_event(second) == {
            "type": "navigate", "url": "https://example.test",
            "target": "new_tab", "context": {"test": True},
        }
        timeout = None
        if "--timeouts" in sys.argv:
            timeout = pool.submit(api, "POST", "image", {"url": "https://example.test/timeout"})
            expired = read_event(first)
            assert read_event(second) == expired and expired["type"] == "fetch_cover_image"
        work = pool.submit(api, "GET", "work/%E3%80%80TEST-001%C2%A0")
        event = read_event(first)
        assert read_event(second) == event
        assert event["type"] == "work_merge_fetch" and event["serial_number"] == "TEST-001"
        actress = pool.submit(api, "GET", "actress/%E6%B5%8B%E8%AF%95?minnano_url=%C2%A0123%E3%80%80")
        act_event = read_event(first)
        assert read_event(second) == act_event
        assert act_event["minnano_url"] == "123" and act_event["actress_jp_name"] == "测试"
        capture = {"出生日期": "2000-01-02", "出身地": "東京都"}
        assert api("POST", "actress-fetch-result", {
            "request_id": act_event["request_id"], "ok": True, "data": capture,
        }) == {"status": "success"}
        assert actress.result() == {"ok": True, "actress_jp_name": "测试", "data": capture}
        result = {
            "request_id": "\u00a0" + event["request_id"] + "\u3000", "ok": True,
            "serial_number": "\u3000TEST-001\u00a0", "merged": {"number": 10**50},
            "per_site": {"javtxt": {"jp_title": "Example"}, "javdb": {}},
        }
        assert api("POST", "work-merge-result", result) == {"status": "success"}
        assert work.result() == {"ok": True, "serial_number": "TEST-001", "data": result["merged"], "per_site": result["per_site"]}
        assert api("POST", "work-merge-result", result) == {"status": "ignored"}

        top = pool.submit(api, "GET", "top-actresses")
        event = read_event(first)
        assert read_event(second) == event and event["type"] == "javtxt_top_actresses_fetch"
        assert api("POST", "top-actresses-result", {"request_id": event["request_id"], "ok": True, "names": ["测试"]}) == {"status": "success"}
        assert top.result()["names"] == ["测试"]

        url = {"url": "https://example.test/image"}
        dimensions = pool.submit(api, "POST", "image-dimensions", url)
        event = read_event(first)
        assert read_event(second) == event and event["type"] == "fetch_image_dimensions"
        assert event["url"] == url["url"]
        result = {"request_id": event["request_id"], "ok": True, "width": 2184, "height": 1468}
        assert api("POST", "image-dimensions-result", result | {"width": -1}, expected=400)
        assert api("POST", "image-dimensions-result", result) == {"status": "success"}
        assert dimensions.result() == {"success": True, "width": 2184, "height": 1468}

        dimensions = pool.submit(api, "POST", "image-dimensions", url)
        event = read_event(first)
        assert read_event(second) == event and event["type"] == "fetch_image_dimensions"
        assert api("POST", "image-dimensions-result", {
            "request_id": event["request_id"], "ok": False, "error": "unsupported format",
        }) == {"status": "success"}
        assert dimensions.result() == {"success": False, "message": "unsupported format"}

        image = pool.submit(api, "POST", "image", url)
        event = read_event(first)
        assert read_event(second) == event and event["type"] == "fetch_cover_image"
        assert api("POST", "cover-image-fetch-result", {
            "request_id": event["request_id"], "ok": True, "content_base64": "AQ==",
        }) == {"status": "success"}
        assert image.result()["success"] is False

        image = pool.submit(api, "POST", "image", url)
        event = read_event(first)
        assert read_event(second) == event
        cover = base64.b64encode(b"x" * (30 * 1024 * 1024)).decode()
        assert api("POST", "cover-image-fetch-result", {
            "request_id": event["request_id"], "ok": True, "content_base64": cover,
        }) == {"status": "success"}
        assert image.result() == {"success": True, "image": cover}
        if timeout:
            assert timeout.result() == {"success": False, "image": None, "message": "未在时限内返回图片"}

        with closing(socket.create_connection((HOST, PORT))) as aborted:
            aborted.sendall(b"GET /api/v1/work/ABORT HTTP/1.1\r\nHost: localhost\r\n\r\n")
            event = read_event(first)
            assert read_event(second) == event and event["serial_number"] == "ABORT"
        time.sleep(1.2)
        assert api("POST", "work-merge-result", {
            "request_id": event["request_id"], "ok": True,
        }) == {"status": "ignored"}

    deadline = time.monotonic() + 4
    while api("GET", "exist")["extension_connected"]:
        assert time.monotonic() < deadline, "closed SSE clients still reported as connected"
        time.sleep(0.1)
    while api("POST", "navigate", {"url": "https://example.test"})["count"]:
        assert time.monotonic() < deadline, "closed SSE clients were not removed"
        time.sleep(0.1)

    status, headers, body = call("POST", "/api/v1/check_existence?q=a%2Bb", body=b"\x00bytes", headers={
        "Content-Type": "application/octet-stream", "X-Business": "demo",
        "Connection": "close, X-Hop", "X-Hop": "strip",
    })
    assert status == 418 and headers["X-Upstream"] == "preserved" and body == b"answer:\x00bytes"
    assert api("POST", "cloudflare-challenge-notify", {
        "url": "https://example.test/challenge", "site": "javtxt",
        "phase": "detail", "serial": "TEST-001", "merge_request_id": "request-123",
    }) == {"status": "success", "message": "notified"}
    upstream.shutdown()
    upstream.server_close()
    assert api("GET", "unavailable", expected=502)["detail"] == "worker proxy upstream unavailable"


def main(executable):
    global PORT
    with closing(socket.socket()) as probe:
        probe.bind((HOST, 0))
        PORT = probe.getsockname()[1]
    with ThreadingHTTPServer((HOST, 0), Upstream) as upstream:
        Thread(target=upstream.serve_forever, daemon=True).start()
        env = os.environ | {
            "DARKEYE_MAIN_BASE_URL": f"http://{HOST}:{upstream.server_port}/desktop/",
            "MOSAIC_BRIDGE_PORT": str(PORT),
        }
        process = subprocess.Popen([str(Path(executable).resolve())], env=env)
        try:
            deadline = time.monotonic() + 5
            while True:
                try:
                    assert process.poll() is None, process.returncode
                    api("GET", "health")
                    break
                except ConnectionError:
                    if time.monotonic() >= deadline:
                        raise
                    time.sleep(0.05)
            exercise(upstream)
        finally:
            process.terminate()
            process.wait(timeout=5)
            upstream.shutdown()
    print("Mosaic protocol smoke test passed.")


if __name__ == "__main__":
    main(sys.argv[1])
