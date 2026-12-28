"""Local stand-ins for Hi3D and Tripo (no network, nothing is paid): what their documents say on 2026-12-28 and what paid calls showed, faults included. The answers to
a call that goes well are formed as the five of 2026-12-28 were: a job's id is of their form, credits are a number with a fraction, and Hi3D says them from the first time that it is asked. State is in memory and shared by the processes that a test runs."""

from __future__ import annotations

import base64
import json
import re
import time
import uuid
from urllib.parse import parse_qs, urlsplit

from fake_openrouter import _Handler, _Server

ACCESS, SECRET, TRIPO_KEY = "hi-access", "hi-secret", "tr-key"


class FakeServices(_Server):
    """``mesh``: what each job gives; ``meshes``: what those give that were created first, in their order. ``once``: {what goes wrong: how often, or the answer that is given once}; ``faults``: what is so all the time
    (``credits``: another number that a job took, None for none said; ``credits_once``: it is said the first time that a finished job is asked for; ``echoes``: what every answer repeats, as a careless service would).
    ``jobs``: those that were created, in their order."""

    def __init__(self, mesh: bytes):
        super().__init__(Handler)
        self.meshes: list[bytes] = []
        self.mesh, self.once, self.faults, self.jobs, self.refused, self.links, self.tokens, self.asked, self.running = mesh, {}, {}, [], [], 0, 0, [], False

    def env(self) -> dict:
        return {"PALLADION_HI3D_API": self.url + "/open-api/v1", "PALLADION_TRIPO_API": self.url + "/v3", "HI3D_ACCESS_KEY": ACCESS, "HI3D_SECRET_KEY": SECRET, "TRIPO_API_KEY": TRIPO_KEY}

    def mesh_of(self, path: str) -> bytes:
        n = int(path.split("/")[2])
        return self.meshes[n] if n < len(self.meshes) else self.mesh

    def token(self) -> str:
        return f"token-{self.tokens}-of-some-length"

    def met(self, fault: str):
        """What is to go wrong now: ``once``, that often where it is a number and else a single time."""
        with self.lock:
            value = self.once.pop(fault, None)
            if isinstance(value, int) and value > 1:
                self.once[fault] = value - 1
            return value

    def created(self, wait: float = 10) -> None:
        """Until what a killed client left in the socket has been taken."""
        until = time.monotonic() + wait
        while not self.jobs and time.monotonic() < until:
            time.sleep(.02)


class Handler(_Handler):
    @property
    def s(self) -> FakeServices:
        return self.server.owner

    def reply(self, status: int, body, head=()):
        if (echo := self.s.faults.get("echoes")) is not None and isinstance(body, dict):
            body = {**body, **{k: f"{body.get(k, '')} {echo}" for k in ("msg", "message")}, "echo": echo}
            if isinstance(body.get("data"), dict) and "error_message" in body["data"]:
                body["data"]["error_message"] = echo
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        for k, v in (("Content-Length", str(len(data))), *head):
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def body(self) -> bytes:
        return self.rfile.read(int(self.headers.get("Content-Length", 0)))

    def form(self) -> dict:
        edge = self.headers["Content-Type"].split("boundary=")[1].encode()
        out = {}
        for part in self.body().split(b"--" + edge)[1:-1]:
            head, value = part[2:-2].split(b"\r\n\r\n", 1)
            out[re.search(rb'name="([^"]+)"', head)[1].decode()] = value if b"filename=" in head else value.decode()
        return out

    def taken(self, service: str, what: dict, credits) -> dict | None:
        """The job, or None where the answer is lost on its way."""
        n = uuid.uuid5(uuid.NAMESPACE_URL, f"{service}-job-{len(self.s.jobs) + 1:04d}")
        job = {"id": f"{n.hex}.a-merchant-api.{n.hex[:10].title()}" if service == "hi3d" else str(n), "service": service, "what": what, "credits": credits, "at": time.time(), "polls": 0}
        with self.s.lock:
            self.s.jobs.append(job)
        if self.s.met("lose_reply"):
            self.close_connection = True
            self.connection.close()
            return None
        return job

    def do_POST(self):
        path = urlsplit(self.path).path
        auth = self.headers.get("Authorization", "")
        if path == "/open-api/v1/auth/token":
            self.body()
            if auth != "Basic " + base64.b64encode(f"{ACCESS}:{SECRET}".encode()).decode():
                return self.reply(200, {"code": 40010000, "message": "client credentials are invalid"})
            self.s.tokens += 1
            return self.reply(200, {"code": 200, "data": {"accessToken": self.s.token(), "tokenType": "Bearer", "nonce": "one-of-twenty-signs."}, "msg": "success"})
        if path == "/open-api/v1/submit-task":
            form = self.form()
            assert auth == f"Bearer {self.s.token()}"
            if refused := self.s.met("submit"):
                self.s.refused.append(form)
                return self.reply(*refused)
            if (job := self.taken("hi3d", form, 45.0)) is not None:
                self.reply(200, {"code": 200, "data": {"task_id": job["id"], "credits_consumed": None}, "msg": "success"})
            return
        if auth != f"Bearer {TRIPO_KEY}":
            return self.reply(401, {"code": 1002, "message": "Authentication failed"})
        if path == "/v3/files":
            self.s.asked.append(self.form()["file"])
            return self.reply(*(self.s.met("upload") or (200, {"code": 0, "status": "success", "data": {"file_token": "file_abc123"}})))
        if path == "/v3/generation/image-to-model":
            body = json.loads(self.body())
            if refused := self.s.met("submit"):
                self.s.refused.append(body)
                return self.reply(*refused)
            if (job := self.taken("tripo", body, 50.0)) is not None:
                self.reply(200, {"code": 0, "status": "success", "data": {"task_id": job["id"], "type": "image_to_model", "status": "queued"}})
            return
        self.reply(404, {"code": 4001})

    def do_GET(self):
        at = urlsplit(self.path)
        if at.path.startswith("/file/"):
            mesh = self.s.mesh_of(at.path)
            if self.s.met("expired"):
                return self.reply(403, b"<Error>Request has expired</Error>")
            if self.s.met("cut"):  # it breaks off, as its length says
                self.send_response(200)
                self.send_header("Content-Length", str(len(mesh)))
                self.end_headers()
                self.wfile.write(mesh[:len(mesh) // 2])
                self.close_connection = True
                return
            if self.s.met("short"):  # it is shorter than it says itself to be
                return self.reply(200, mesh[:len(mesh) // 2])
            assert not self.headers.get("Authorization")
            return self.reply(200, mesh)
        if at.path == "/open-api/v1/query-task":
            if self.headers["Authorization"] != f"Bearer {self.s.token()}" or self.s.met("token_ran_out"):
                return self.reply(200, {"code": 40010001, "msg": "token expired"})
            return self.state("hi3d", parse_qs(at.query)["task_id"][0])
        if at.path == "/v3/account/usage/history":
            if down := self.s.met("history"):
                return self.reply(*down)
            items = [{"type": "image_to_model", "task_id": j["id"], "status": "success", "currency": "USD", "model_version": j["what"]["model"], "credits_consumed": j["credits"], "cost_amount": "0.50",
                      "external_task_id": j["what"].get("external_task_id")} for j in self.s.jobs if j["service"] == "tripo" and not self.s.running]
            first = "cursor" not in parse_qs(at.query)  # its page comes in two
            return self.reply(200, {"code": 0, "data": {"items": [] if first else items, "has_more": first, "next_cursor": "c2" if first else None}})
        if at.path.startswith("/v3/tasks/"):
            return self.state("tripo", at.path.rsplit("/", 1)[1])
        self.reply(404, {"code": 4001})

    def state(self, service: str, id_: str):
        if down := self.s.met("poll"):
            return self.reply(*down)
        job = next((j for j in self.s.jobs if j["id"] == id_), None)
        hi = service == "hi3d"
        if job is None:
            return self.reply(200, {"code": 10000000, "msg": "system error"}) if hi else self.reply(404, {"code": 2001, "message": "The task is not found"})
        job["polls"] += 1
        if self.s.faults.get("fails"):
            if hi:
                return self.reply(200, {"code": 50010001, "msg": "generate failed."})
            return self.reply(200, {"code": 0, "data": {"task_id": id_, "status": "failed", "error_code": 2018, "error_message": "Task processing timeout"}})
        if job["polls"] <= self.s.faults.get("busy", 1):
            return self.reply(200, {"code": 200, "data": {"task_id": id_, "credits_consumed": self.s.faults.get("credits", job["credits"]), "state": "processing"}, "msg": "success"} if hi else {"code": 0, "data": {"task_id": id_, "status": "running", "progress": 40}})
        took = self.s.faults.get("credits", job["credits"])
        if self.s.faults.get("credits_once") and job.get("told"):
            took = None
        job["told"] = True
        said = {} if took is None else {"credits_consumed": took}
        self.s.links += 1
        url, cover = (f"{self.s.url}/file/{self.s.jobs.index(job)}/{self.s.links}{part}?signed=secret" for part in ("", "/cover.webp"))
        if hi:
            return self.reply(200, {"code": 200, "data": {"task_id": id_, "state": "success", **said, "id": f"{id_}_0", "url": url, "cover_url": cover}, "msg": "success"})
        gone = bool(self.s.faults.get("gone"))
        self.reply(200, {"code": 0, "data": {"task_id": id_, "status": "success", "progress": 100, "input": {"model_version": job["what"]["model"]}, **said, **self.s.faults.get("priced", {"cost_amount": "0.50", "currency": "USD"} if said else {}),
                                             "files_expired": gone, "files_expire_at": "2027-01-05T00:00:00Z", **({} if gone else {"output": {"model_url": url, "rendered_image_url": cover}})}})
