"""ComfyUI without a window: its server as a child, graphs sent to it, files back.

A graph is ComfyUI's API form, ``{id: {"class_type", "inputs"}}``; ``Graph`` builds one with plain calls.
"""

from __future__ import annotations

import ctypes
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path


def dies_with_us() -> None:
    """In a child, before its program: it is killed when the worker ends, however that ends, so no lane is taken for free
    while a program of its last worker still holds the card. (Linux; elsewhere the worker's own ending has to do.)"""
    if sys.platform == "linux":
        ctypes.CDLL(None).prctl(1, 9)  # PR_SET_PDEATHSIG, SIGKILL


class Graph(dict):
    """``g("KSampler", steps=8, model=m)`` adds a node and returns its first output; ``out[1]`` is its second."""

    def __call__(self, kind, _more=None, **inputs):
        name = str(len(self) + 1)
        self[name] = {"class_type": kind, "inputs": {k: list(v) if isinstance(v, Out) else v
                                                     for k, v in {**inputs, **(_more or {})}.items()}}
        return Out((name, 0))


class Out(tuple):
    def __getitem__(self, slot):
        return Out((tuple.__getitem__(self, 0), slot))

    def __iter__(self):
        return iter((tuple.__getitem__(self, 0), tuple.__getitem__(self, 1)))


class Comfy:
    """``card_gb``: what it may take of the card (0: all of it)."""

    def __init__(self, root: Path, card_gb: float = 0):
        self.root = root
        for folder in ("in", "out", "tmp", "user", "empty", "log"):
            (root / folder).mkdir(exist_ok=True)
        self.port = 18000 + os.getpid() % 2000
        self.url = f"http://127.0.0.1:{self.port}"
        command = [
            str(root / "venv/bin/python"), "main.py", "--port", str(self.port), "--disable-auto-launch", "--offline",
            "--disable-all-custom-nodes", "--disable-metadata", "--front-end-root", str(root / "empty"),
            "--models-directory", str(root / "models"), "--input-directory", str(root / "in"),
            "--output-directory", str(root / "out"), "--temp-directory", str(root / "tmp"),
            "--user-directory", str(root / "user"), "--database-url", "sqlite:///:memory:",
        ]
        environment = dict(os.environ)
        if card_gb:
            has = subprocess.run(["nvidia-smi", "--query-gpu=memory.total", "--format=csv,noheader,nounits"],
                                 capture_output=True, text=True, check=True).stdout.split()
            command += ["--reserve-vram", str(round(float(has[0]) / 1024 - 0.3 - card_gb, 1))]
            # And what torch would take beyond it is refused there, so whoever shares the card doesn't lose it.
            environment["PYTORCH_ALLOC_CONF"] = f"per_process_memory_fraction:{card_gb * 1024 / float(has[0]):.3f}"
        self.log = root / "log" / f"comfy-{self.port}.log"
        with open(self.log, "wb") as log:
            self.server = subprocess.Popen(command, cwd=root / "comfy", stdin=subprocess.DEVNULL, stdout=log, stderr=log, env=environment,
                                           preexec_fn=dies_with_us)

    def ready(self) -> None:
        """Waits until it answers."""
        until = time.monotonic() + 240
        while time.monotonic() < until:
            self._alive()
            try:
                urllib.request.urlopen(self.url + "/system_stats", timeout=2)
                return
            except (urllib.error.URLError, OSError):
                time.sleep(0.3)
        raise RuntimeError("ComfyUI did not start within four minutes")

    def _alive(self) -> None:
        if self.server.poll() is not None:
            raise RuntimeError(f"ComfyUI ended with {self.server.returncode}: {self.log.read_text(errors='replace')[-800:].strip()}")

    def close(self) -> None:
        self.server.terminate()
        try:
            self.server.wait(20)
        except subprocess.TimeoutExpired:
            self.server.kill()
            self.server.wait()

    def _call(self, path: str, body=None):
        request = urllib.request.Request(self.url + path, None if body is None else json.dumps(body).encode(),
                                         {"Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=60) as reply:
                data = reply.read()
        except urllib.error.HTTPError as error:
            raise RuntimeError(error.read().decode(errors="replace")[:2000]) from None
        return json.loads(data) if data else None

    def run(self, graph: Graph, until: float) -> dict[str, list[Path]]:
        """Runs one graph to its end; the files that its nodes wrote, by node."""
        ticket = self._call("/prompt", {"prompt": dict(graph)})["prompt_id"]
        while not (done := self._call(f"/history/{ticket}").get(ticket)):
            self._alive()
            if time.monotonic() > until:
                raise RuntimeError("it took too long and was stopped")
            time.sleep(0.25)
        if done["status"]["status_str"] != "success":
            words = [m[1] for m in done["status"]["messages"] if m[0] == "execution_error"]
            raise RuntimeError("; ".join(f"{w.get('node_type')}: {w.get('exception_message')}" for w in words)[:2000] or "ComfyUI failed")
        files: dict[str, list[Path]] = {}
        for node, output in done["outputs"].items():
            for entries in output.values():
                for entry in entries if isinstance(entries, list) else ():
                    if isinstance(entry, dict) and "filename" in entry:
                        base = self.root / ("out" if entry.get("type") == "output" else "tmp")
                        files.setdefault(node, []).append(base / entry.get("subfolder", "") / entry["filename"])
        return files
