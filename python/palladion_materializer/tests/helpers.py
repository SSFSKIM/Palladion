"""Manifests, a CLI runner with fault injection, and views of the mock provider and the ledger."""

from __future__ import annotations

import json
import os
import sqlite3
import subprocess
import sys
from pathlib import Path

import pytest

from palladion_materializer.formats import dump_bytes

PROJECT, SCENE = "demo", "riemann"

with_reader = pytest.mark.skipif(sys.version_info < (3, 11), reason="a person is made with Python 3.11 or later, where the package ai-edge-litert is")


def speech(rid="narr/intro", text="Here is x, squared.", model="unrecoverable/speech", cap=None):
    r = {"id": rid, "kind": "speech", "spec": {"provider": "mock", "model": model, "voice": "v", "text": text}}
    if cap is not None:
        r["attempt_cap"] = cap
    return r


def image(rid="gen/sketch", tier="draft", model="unrecoverable/image", prompt="a nebula", conditioning=(), renditions=None, cap=None):
    r = {"id": rid, "kind": "image", "tier": tier,
         "spec": {"provider": "mock", "model": model, "prompt": prompt, "aspect": [16, 9]},
         "conditioning": list(conditioning)}
    if renditions:
        r["renditions"] = renditions
    if cap is not None:
        r["attempt_cap"] = cap
    return r


def video(rid="gen/clip", tier="draft", model="recoverable/video", prompt="push in", conditioning=(), renditions=None, cap=None, duration=2):
    r = {"id": rid, "kind": "video", "tier": tier,
         "spec": {"provider": "mock", "model": model, "prompt": prompt, "duration_s": duration, "aspect": [16, 9]},
         "conditioning": list(conditioning)}
    if renditions:
        r["renditions"] = renditions
    if cap is not None:
        r["attempt_cap"] = cap
    return r


def manifest(*requests, project=PROJECT, scene=SCENE):
    return {"format": "palladion.requests/1", "project": project, "scene": scene, "requests": list(requests)}


def tree(path: Path) -> dict[str, bytes]:
    """Every file under ``path`` with its bytes (an empty dict when absent)."""
    if not path.exists():
        return {}
    return {str(p.relative_to(path)): p.read_bytes() for p in sorted(path.rglob("*")) if p.is_file()}


class Env:
    """One host's materializer state (home, mock provider, remote) and checkouts under ``root``."""

    def __init__(self, root: Path, remote: str | None = "dir", extra_env: dict | None = None):
        self.root = root
        self.extra_env = extra_env or {}
        self.home = root / "home"
        self.mock_dir = root / "mock"
        self.remote_dir = root / "remote"
        self.remote = f"file://{self.remote_dir}" if remote == "dir" else remote

    def env(self, faults: str | None = None, mock_faults: str | None = None, remote: str | None = "default") -> dict:
        e = {k: v for k, v in os.environ.items() if not k.startswith(("PALLADION_", "HI3D_", "TRIPO_"))}  # no test has a key that buys
        e.update(PALLADION_HOME=str(self.home), PALLADION_MOCK_DIR=str(self.mock_dir), **self.extra_env)
        r = self.remote if remote == "default" else remote
        e["PALLADION_REMOTE"] = r or "none"
        if faults:
            e["PALLADION_FAULTS"] = faults
        if mock_faults:
            e["PALLADION_MOCK_FAULTS"] = mock_faults
        return e

    def checkout(self, name="a", doc=None) -> tuple[Path, Path]:
        """A checkout directory with ``requests.json``; returns (manifest path, lock dir)."""
        d = self.root / name
        d.mkdir(parents=True, exist_ok=True)
        # Each checkout is a worktree of the project: its own project root (C6-D6), so its lock
        # directory has the same place under the root as every other checkout's.
        (d / "palladion.json").write_text(f'{{"format": "palladion.project/1", "project": "{PROJECT}"}}\n')
        m = d / "requests.json"
        if doc is not None:
            m.write_bytes(dump_bytes(doc))
        return m, d / f"{SCENE}.lock"

    def cli(self, *args, faults=None, mock_faults=None, remote="default", **popen) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, "-m", "palladion_materializer.cli", "--json", *map(str, args)],
            env=self.env(faults, mock_faults, remote), capture_output=True, text=True, timeout=120, **popen,
        )

    def spawn(self, *args, faults=None, mock_faults=None) -> subprocess.Popen:
        return subprocess.Popen(
            [sys.executable, "-m", "palladion_materializer.cli", "--json", *map(str, args)],
            env=self.env(faults, mock_faults), stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )

    def materialize(self, m: Path, lock: Path, *ids, faults=None, mock_faults=None, extra=(), remote="default"):
        return self.cli("materialize", "--manifest", m, "--lock-dir", lock, *extra, *ids,
                        faults=faults, mock_faults=mock_faults, remote=remote)

    def calls(self) -> list[dict]:
        p = self.mock_dir / "calls.jsonl"
        return [json.loads(line) for line in p.read_text().splitlines()] if p.exists() else []

    def rows(self) -> list[dict]:
        p = self.home / "ledger.sqlite3"
        if not p.exists():
            return []
        db = sqlite3.connect(p)
        db.row_factory = sqlite3.Row
        try:
            return [dict(r) for r in db.execute("SELECT * FROM attempts ORDER BY id")]
        finally:
            db.close()

    def writes(self) -> list[dict]:
        """The ledger's lock-write journal."""
        p = self.home / "ledger.sqlite3"
        db = sqlite3.connect(p)
        db.row_factory = sqlite3.Row
        try:
            return [dict(r) for r in db.execute("SELECT id, kind, attempt, asset, lock_dir, status FROM lock_writes ORDER BY id")]
        finally:
            db.close()

    def states(self) -> list[str]:
        return [r["state"] for r in self.rows()]


def outcomes(proc: subprocess.CompletedProcess) -> dict[str, dict]:
    assert proc.stdout, proc.stderr
    return {o["asset"]: o for o in json.loads(proc.stdout)["outcomes"]}
