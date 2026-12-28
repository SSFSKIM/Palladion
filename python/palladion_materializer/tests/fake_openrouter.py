"""Local stand-ins for OpenRouter's video and image APIs and for the webhook relay.

Both are threaded HTTP servers on 127.0.0.1 with their state in memory, shared by
the CLI subprocesses a test runs. They follow what ``S4`` recorded of OpenRouter
(reply shapes, the ``completed`` callback, ``/generation`` echoing ``session_id``)
and the relay routes of C6-D12, closely enough to drive the adapters' contracts;
the real services are checked by the opt-in ``-m real`` tests.
"""

from __future__ import annotations

import base64
import json
import re
import subprocess
import tempfile
import threading
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from palladion_materializer.pngio import pattern

KEY = "or-test-key"
RELAY_TOKEN = "relay-test-token"


def tiny_video(seconds: int = 2, size: str = "854x480") -> bytes:
    with tempfile.TemporaryDirectory() as d:
        out = Path(d) / "v.mp4"
        subprocess.run(
            ["ffmpeg", "-v", "error", "-f", "lavfi", "-i", f"color=c=0x336699:s={size}:r=30:d={seconds}",
             "-c:v", "mpeg4", "-pix_fmt", "yuv420p", str(out)],
            check=True, capture_output=True,
        )
        return out.read_bytes()


class _Server:
    def __init__(self, handler_cls):
        self.httpd = ThreadingHTTPServer(("127.0.0.1", 0), handler_cls)
        self.httpd.daemon_threads = True
        self.httpd.owner = self
        self.url = f"http://127.0.0.1:{self.httpd.server_address[1]}"
        self.lock = threading.Lock()
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)
        self.thread.start()

    def close(self):
        self.httpd.shutdown()
        self.httpd.server_close()


class _Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    @property
    def s(self):
        return self.server.owner

    def _send(self, status: int, body: bytes | dict | str = b"", headers: dict | None = None):
        if isinstance(body, dict):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(status)
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _body(self) -> bytes:
        return self.rfile.read(int(self.headers.get("Content-Length") or 0))


class FakeOpenRouter(_Server):
    """``faults``: ``submit_status`` (an HTTP status for every submit), ``drop`` (close the
    connection after a submit is accepted), ``no_callback``, ``job_fails``, ``content_404``,
    ``get_down`` (every GET answers 503)."""

    def __init__(self):
        self.jobs: dict[str, dict] = {}
        self.submits: list[dict] = []  # every request body that created a job
        self.refused: list[dict] = []
        self.faults: dict = {}
        self.video = tiny_video()
        super().__init__(_OpenRouterHandler)

    def charged(self) -> list[dict]:
        return list(self.submits)

    def settle(self, submits: int, relay: "FakeRelay | None" = None, timeout: float = 10.0) -> None:
        """Wait until this many submits were handled (and, with ``relay``, each job's callback has arrived).

        A client killed after sending and before reading leaves its request in the socket: the
        server thread handles it when it gets to it, possibly after the client's process is gone.
        """
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            jobs = [j for j in self.jobs.values() if j.get("session_id")]
            done = len(self.submits) >= submits and (
                relay is None or self.faults.get("no_callback")
                or all(any(d.get("body", {}).get("data", {}).get("id") == j["id"] for d in relay.deliveries.get(j["session_id"], []))
                       for j in jobs))
            if done:
                return
            time.sleep(0.01)
        raise TimeoutError(f"the fake handled {len(self.submits)} of {submits} submits")

    def _deliver(self, job: dict):
        url = job["callback_url"]
        if not url or self.faults.get("no_callback"):
            return
        body = {"type": f"video.generation.{job['status']}",
                "data": {"id": job["id"], "status": job["status"], "usage": {"cost": 0.06},
                         "urls": ["https://signed.example/secret"]}}
        req = urllib.request.Request(url, data=json.dumps(body).encode(), method="POST",
                                     headers={"Content-Type": "application/json"})
        try:
            urllib.request.urlopen(req, timeout=10).read()
        except Exception:  # noqa: BLE001 - an undelivered webhook is the sender's to retry
            pass


class _OpenRouterHandler(_Handler):
    def _authorized(self) -> bool:
        if self.headers.get("Authorization") != f"Bearer {KEY}":
            self._send(401, {"error": {"message": "bad key"}})
            return False
        return True

    def do_POST(self):
        s: FakeOpenRouter = self.s
        body = json.loads(self._body())
        if not self._authorized():
            return
        status = s.faults.get("submit_status")
        if status and status < 500:
            s.refused.append(body)
            return self._send(status, {"error": {"message": f"refused {status}"}})
        with s.lock:
            n = len(s.submits) + 1
            kind = "vid" if self.path == "/videos" else "img"
            job = {"id": f"gen-{kind}-{n}-fake", "status": "failed" if s.faults.get("job_fails") else "completed",
                   "session_id": body.get("session_id"), "callback_url": body.get("callback_url")}
            s.jobs[job["id"]] = job
            s.submits.append(body)
        if status:  # created, then a 5xx
            return self._send(status, "upstream error")
        if s.faults.get("drop"):
            self.close_connection = True
            self.connection.shutdown(2)
            return
        if self.path == "/videos":
            threading.Timer(0.05, s._deliver, args=(job,)).start()  # first: a client that was killed breaks the reply off
            self._send(202, {"id": job["id"], "polling_url": f"{s.url}/videos/{job['id']}", "status": "pending"})
            return
        png = pattern(1536, 864, b"fake-image-" + str(n).encode())
        self._send(200, {"created": 1, "data": [{"b64_json": base64.b64encode(png).decode(), "media_type": "image/png"}],
                         "usage": {"cost": 0.015465}}, {"x-generation-id": job["id"]})

    def do_GET(self):
        s: FakeOpenRouter = self.s
        if not self._authorized():
            return
        if s.faults.get("get_down"):  # every read endpoint failing (OpenRouter's metadata and content)
            return self._send(503, "unavailable")
        m = re.match(r"^/videos/([^/?]+)(/content\?index=0)?$", self.path)
        if m:
            job = s.jobs.get(m.group(1))
            if job is None:
                return self._send(404, {"error": {"message": "not found"}})
            if m.group(2):
                if s.faults.get("content_404"):
                    return self._send(404, "gone")
                return self._send(200, s.video, {"Content-Type": "video/mp4"})
            return self._send(200, {"id": job["id"], "status": job["status"], "usage": {"cost": 0.06},
                                    "unsigned_urls": [f"{s.url}/videos/{job['id']}/content?index=0"],
                                    "urls": ["https://signed.example/secret"]})
        m = re.match(r"^/generation\?id=(.+)$", self.path)
        if m:
            job = s.jobs.get(m.group(1))
            if job is None:
                return self._send(404, {"error": {"message": "not found"}})
            return self._send(200, {"data": {"id": job["id"], "session_id": job["session_id"], "total_cost": 0.06}})
        self._send(404, "no route")


class FakeRelay(_Server):
    """The relay's routes; archives a completed job from the fake OpenRouter (with its key)."""

    def __init__(self, openrouter: FakeOpenRouter):
        self.openrouter = openrouter
        self.expected: set[str] = set()
        self.deliveries: dict[str, list] = {}
        self.content: dict[str, bytes] = {}
        self.archive: dict[str, dict] = {}
        self.down = False
        super().__init__(_RelayHandler)

    def _archive(self, cid: str, job: str):
        o = self.openrouter
        j = o.jobs.get(job)
        if j and j["status"] == "completed" and j["session_id"] == cid:
            self.content[cid] = o.video
            self.archive[cid] = {"job": job, "session_id": cid, "size": len(o.video), "cost": "0.06"}


class _RelayHandler(_Handler):
    def _route(self):
        m = re.match(r"^/v1/(expect|hook|content)/(pldn-[0-9a-f]{32})$", self.path)
        return (m.group(1), m.group(2)) if m else (None, None)

    def do_PUT(self):
        s: FakeRelay = self.s
        route, cid = self._route()
        self._body()
        if s.down:
            return self._send(503, "down")
        if route != "expect" or self.headers.get("Authorization") != f"Bearer {RELAY_TOKEN}":
            return self._send(401, "unauthorized")
        s.expected.add(cid)
        self._send(201, "expected")

    def do_POST(self):
        s: FakeRelay = self.s
        route, cid = self._route()
        body = json.loads(self._body())
        if route != "hook" or cid not in s.expected:
            return self._send(404, "not expected")
        body.get("data", {}).pop("urls", None)
        s.deliveries.setdefault(cid, []).append({"received_at": "2026-12-07T00:00:00Z", "headers": {}, "body": body})
        if body["data"]["status"] == "completed":
            s._archive(cid, body["data"]["id"])
        self._send(200, "ok")

    def do_GET(self):
        s: FakeRelay = self.s
        route, cid = self._route()
        if self.headers.get("Authorization") != f"Bearer {RELAY_TOKEN}":
            return self._send(401, "unauthorized")
        if route == "hook":
            return self._send(200, {"expected": cid in s.expected, "deliveries": s.deliveries.get(cid, []),
                                    "archive": s.archive.get(cid), "owed": []})
        if route == "content":
            if cid in s.content:
                return self._send(200, s.content[cid], {"Content-Type": "video/mp4"})
            return self._send(404, "not archived")
        self._send(404, "no route")
