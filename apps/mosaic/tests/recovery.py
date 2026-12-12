"""Interrupt a work request and verify that Mosaic accepts a fresh browser session."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, closing
from http.client import RemoteDisconnected
import os
from pathlib import Path
import socket
import subprocess
import sys
import time

import smoke


def launch(executable):
    environment = os.environ | {"MOSAIC_BRIDGE_PORT": str(smoke.PORT)}
    return subprocess.Popen([str(Path(executable).resolve())], env=environment)


def wait_for_health(process):
    deadline = time.monotonic() + 5
    while process.poll() is None:
        try:
            smoke.api("GET", "health")
            return
        except ConnectionError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.05)
    raise AssertionError(f"Mosaic exited unexpectedly ({process.returncode})")


def stop(process):
    if process.poll() is None:
        process.kill()
    process.wait(timeout=5)


def finish_work(pool, browser, stale_id=None):
    future = pool.submit(smoke.api, "GET", "work/TEST-001")
    event = smoke.read_event(browser)
    assert event["type"] == "work_merge_fetch", event
    assert event["serial_number"] == "TEST-001", event
    request_id = event["request_id"]
    merged = {"serial_number": "TEST-001", "jp_title": "Recovered work"}
    if stale_id is not None:
        assert request_id != stale_id
        assert smoke.api("POST", "work-merge-result", {
            "request_id": stale_id, "ok": True, "merged": merged,
        }) == {"status": "ignored"}
    assert smoke.api("POST", "work-merge-result", {
        "request_id": request_id, "ok": True, "merged": merged,
    }) == {"status": "success"}
    assert future.result(timeout=5)["data"] == merged


def main(executable):
    with closing(socket.socket()) as probe:
        probe.bind((smoke.HOST, 0))
        smoke.PORT = probe.getsockname()[1]

    with ThreadPoolExecutor() as pool:
        process = launch(executable)
        try:
            wait_for_health(process)
            with ExitStack() as stack:
                browser = smoke.subscribe(stack)
                pending = pool.submit(smoke.api, "GET", "work/TEST-001")
                stale_id = smoke.read_event(browser)["request_id"]
                stop(process)
                try:
                    pending.result(timeout=5)
                except (RemoteDisconnected, ConnectionResetError):
                    pass
                else:
                    raise AssertionError("Interrupted request unexpectedly completed")
        finally:
            stop(process)

        process = launch(executable)
        try:
            wait_for_health(process)
            smoke.api("GET", "work/TEST-001", expected=503)
            with ExitStack() as stack:
                finish_work(pool, smoke.subscribe(stack), stale_id)
            # A new browser process creates a fresh SSE connection after its old socket closes.
            with ExitStack() as stack:
                finish_work(pool, smoke.subscribe(stack))
        finally:
            stop(process)


if __name__ == "__main__":
    main(sys.argv[1])
