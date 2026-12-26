"""Run ComfyUI without a window: start its server for the length of a `with`, send it graphs, get files back.

    with Comfy(card_gb=6.5) as comfy:
        files = comfy.run(graph)            # {node id: [paths]}

A graph is ComfyUI's API form, {id: {"class_type": ..., "inputs": {...}}}; `Graph` builds one with plain calls.
`PBW` (default ~/pbw) holds `comfy/` (a checkout), `m/` (the models, in ComfyUI's folders), `in/` and `out/`.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(os.environ.get("PBW", Path.home() / "pbw"))


class Graph(dict):
    """`g("KSampler", steps=8, model=g_model)` adds a node and returns its first output; `out[1]` is the second."""

    def __call__(self, kind, _more=None, **inputs):
        name = str(len(self) + 1)
        inputs.update(_more or {})
        self[name] = {
            "class_type": kind,
            "inputs": {key: list(value) if isinstance(value, Out) else value for key, value in inputs.items()},
        }
        return Out((name, 0))


class Out(tuple):
    def __getitem__(self, slot):
        return Out((tuple.__getitem__(self, 0), slot))

    def __iter__(self):
        return iter((tuple.__getitem__(self, 0), tuple.__getitem__(self, 1)))

    @property
    def node(self):
        return tuple.__getitem__(self, 0)


class Comfy:
    """`card_gb`: what it may take of the card (None: all of it). Its own process keeps to that by an allocator limit."""

    def __init__(self, card_gb=None, port=None, flags=()):
        self.port = port or 18000 + os.getpid() % 2000
        self.url = f"http://127.0.0.1:{self.port}"
        self.card_gb = card_gb
        self.flags = list(flags)

    def __enter__(self):
        (ROOT / "log").mkdir(exist_ok=True)
        self.log = open(ROOT / "log" / f"comfy-{self.port}.log", "w")
        command = [
            sys.executable, "main.py", "--port", str(self.port), "--disable-auto-launch", "--offline",
            "--disable-all-custom-nodes", "--disable-metadata", "--front-end-root", str(ROOT / "empty"),
            "--models-directory", str(ROOT / "m"), "--input-directory", str(ROOT / "in"),
            "--output-directory", str(ROOT / "out"), "--temp-directory", str(ROOT / "tmp"),
            "--user-directory", str(ROOT / "user"), "--database-url", "sqlite:///:memory:", *self.flags,
        ]  # fmt: skip
        environment = dict(os.environ)
        if self.card_gb:
            has = subprocess.run(["nvidia-smi", "--query-gpu=memory.total", "--format=csv,noheader,nounits"], capture_output=True, text=True).stdout.split()
            command += ["--reserve-vram", str(round(float(has[0]) / 1024 - .3 - self.card_gb, 1))]
        for folder in ("user", "tmp"):
            (ROOT / folder).mkdir(exist_ok=True)
        self.server = subprocess.Popen(command, cwd=ROOT / "comfy", stdout=self.log, stderr=self.log, env=environment)
        for _ in range(240):
            if self.server.poll() is not None:
                raise SystemExit(f"ComfyUI ended while starting: see {self.log.name}")
            try:
                urllib.request.urlopen(self.url + "/system_stats", timeout=2)
                return self
            except (urllib.error.URLError, OSError):
                time.sleep(0.5)
        raise SystemExit("ComfyUI did not start within two minutes")

    def __exit__(self, *_):
        self.server.terminate()
        try:
            self.server.wait(20)
        except subprocess.TimeoutExpired:
            self.server.kill()
        self.log.close()

    def _call(self, path, body=None):
        request = urllib.request.Request(
            self.url + path, json.dumps(body).encode() if body is not None else None, {"Content-Type": "application/json"}
        )
        try:
            return json.load(urllib.request.urlopen(request, timeout=30))
        except urllib.error.HTTPError as error:
            raise RuntimeError(error.read().decode()[:3000]) from None

    def run(self, graph):
        """Runs one graph to its end; the files its nodes wrote, by node. Raises with the node's own message."""
        ticket = self._call("/prompt", {"prompt": dict(graph)})["prompt_id"]
        while True:
            time.sleep(0.25)
            if self.server.poll() is not None:
                raise RuntimeError("ComfyUI's server ended")
            done = self._call(f"/history/{ticket}").get(ticket)
            if done:
                break
        if done["status"]["status_str"] != "success":
            words = [m[1] for m in done["status"]["messages"] if m[0] == "execution_error"]
            raise RuntimeError(json.dumps(words, indent=1)[:4000])
        files = {}
        for node, output in done["outputs"].items():
            for entries in output.values():
                for entry in entries if isinstance(entries, list) else ():
                    if isinstance(entry, dict) and "filename" in entry:
                        base = ROOT / ("out" if entry.get("type") == "output" else "tmp")
                        files.setdefault(node, []).append(base / entry.get("subfolder", "") / entry["filename"])
        return files
