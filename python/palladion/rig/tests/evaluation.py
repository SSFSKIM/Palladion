"""Read pld-ir's evaluation one frame at a time: even a short film can print gigabytes."""

from __future__ import annotations

import json
import subprocess
from collections.abc import Iterator
from pathlib import Path


def build(wire: bytes, tmp: Path, pld_ir: str) -> Path:
    source, package = tmp / "s.wire", tmp / "s.pldn"
    source.write_bytes(wire)
    subprocess.run([pld_ir, "build", source, "-o", package], check=True, stdout=subprocess.DEVNULL)
    return package


def nodes(package: Path, pld_ir: str) -> list[dict]:
    return json.loads(subprocess.check_output([pld_ir, "dump", package]))["composition"]["nodes"]


def lines(package: Path, pld_ir: str, frames: str | None = None) -> Iterator[bytes]:
    """One JSON line per frame. Leave diagnostics on pytest's stderr."""
    cmd = [pld_ir, "evaluate", package]
    if frames is not None:
        cmd.extend(["--frames", frames])
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as process:
        yield from process.stdout
        if process.wait():
            raise subprocess.CalledProcessError(process.returncode, cmd)


def frames_by_id(package: Path, pld_ir: str, frames: str | None = None) -> Iterator[dict]:
    """All nodes, even the unnamed ones."""
    for line in lines(package, pld_ir, frames):
        yield json.loads(line)["nodes"]


def iter_values(scene, tmp: Path, pld_ir: str, frames: str | None = None, *, at=None) -> Iterator[dict]:
    """Each frame's named nodes, by key. For long films take just the measurements needed as they pass."""
    package = build(scene.to_wire(at=at), tmp, pld_ir)
    # In pld_ir.cpp's evaluate, only node IDs are numeric object keys, in package order.
    # Skip over unnamed nodes without decoding their properties and geometry.
    named = [(f'"{n["id"]}":', n["key"]) for n in nodes(package, pld_ir) if n.get("key")]
    decoder = json.JSONDecoder()
    for line in lines(package, pld_ir, frames):
        text = line.decode()
        frame, pos = {}, 0
        for prefix, key in named:
            start = text.index(prefix, pos) + len(prefix)
            frame[key], pos = decoder.raw_decode(text, start)
        yield frame


def values(scene, tmp: Path, pld_ir: str, frames: str | None = None, *, at=None) -> list[dict]:
    """For tests that look back and forth through the named nodes."""
    return list(iter_values(scene, tmp, pld_ir, frames, at=at))
