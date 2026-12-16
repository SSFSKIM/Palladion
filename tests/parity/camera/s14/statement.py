"""S14's problem statement against the pinned Manim (K3 2b, "Proving the gap closes", step 5):
the whole translation (`scene.py --full`, whose statement is a `Tex` setting
`\\parbox{12cm}{\\raggedright ...}` with `tex_environment=None`, now a paragraph), frame 0
and the first frames of call 0, which fades the statement out from t = 0.

    python3 tests/parity/camera/s14/statement.py --manim MANIM --out DIR [--renderer gpu|cpu]

MANIM is a directory, or a tar file, holding the pinned release's PNGs of S14
(`S14_P14Solve0000.png`, ...: the release writes every frame of a play, so for call 0, the
scene's first play, a PNG's index is its absolute frame). Their SHA-256s are checked against
`MANIM_SHA256` below, so the comparison reads exactly the frames recorded here. The gate job
`k3-s14-statement` delivers them as a blob (`ci/blobs/k3-s14.json`).

Each frame of `FRAMES` is rendered at 1920 x 1080 (`--renderer gpu`: the daemon's preview
preset, Metal on macOS and Vulkan on Linux; `cpu`: Tier 0's CPU path, no device) and compared
with Manim's, over the whole frame and over each band of frame 0's ink (the statement's two
lines, the system's two, the choices, the credit; bands are found on Manim's frame 0 and
kept for every frame):
- `mean_abs`: the mean absolute difference, in 8-bit codes over the three channels;
- `over_48`: the pixels where a channel differs by more than 48;
- `ink_iou`: the intersection over union of the two ink masks (luma above 96);
- `ink_ratio`: our ink's sum over Manim's (the fade's progress agrees when it is near 1);
- `shift_px`: our ink centroid less Manim's, (x, y) in pixels;
- `aligned_iou`, `aligned_mean_abs`, `aligned_by` (bands only): the same with our band moved
  by the whole pixels, within 4 either way, that give the best IoU, so a band placed a few
  pixels off (its neighbours' sizes move it) still shows how its own glyphs agree.

DIR receives `statement.json`; our PNG and a greyscale difference image (the largest
channel's absolute difference, times 4) for frames 0 and 20; and a quarter-size preview of
ours for every frame. Manim's frames are the blob's, not copied back. Nothing is judged pass or fail: the numbers are the
evidence the 2b note asks for. Exit 0 when every frame rendered and compared."""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parents[1]), str(HERE.parent)]
import measure  # noqa: E402

_spec = importlib.util.spec_from_file_location("s14_compare", HERE / "compare.py")
C = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(C)

FRAMES = (0, 1, 2, 3, 4, 5, 10, 20)
# The pinned release's PNGs of these frames (C3 V10's scratch render of S14, the one
# `manim_frames.json` names), by absolute frame.
MANIM_SHA256: dict[int, str] = {
    0: "f60a1ad7cee0da4eaedcf81cd49bbd4c62d012443a19ffa426bee0a0dab7a0d7",
    1: "89518704be0b5315023a4f5f48306defa5555a6cd7da40e40c7490d1bf446363",
    2: "acfecdfbbe54f8a822785a38166dde18aa66743d9c9957a5d39182be9e71a072",
    3: "167d55bc69a280e5f1fa44ac2d86c84471072534fa7c38f12a0da96ad99d840b",
    4: "5315270b5fdca682360eb7ca663e194504905ea95e8f3be97bccf007df2b5220",
    5: "d0397fa1e61069989db05b28402d7c4f3167dd0b8ad8765b39074954dcf13146",
    10: "3e7a656c84121a6aedb2c57c52e35e3005c1e9fb292e48bff4d0b7fefff0230f",
    20: "67310fc7f8acb087f833b95f2c1e4d6c57df05c254e1fb10aecb3ebfb698c7f8",
}


def manim_frames(src: Path, scratch: Path) -> Path:
    if src.is_file():
        out = scratch / "manim"
        out.mkdir()
        with tarfile.open(src) as tar:
            tar.extractall(out, filter="data")
        return out
    return src


def bands(ink: np.ndarray) -> list[tuple[int, int]]:
    """Row bands of ink separated by at least 12 empty rows."""
    rows = np.flatnonzero(ink.any(axis=1))
    out, start = [], None
    for a, b in zip(rows, list(rows[1:]) + [None]):
        start = a if start is None else start
        if b is None or b - a > 12:
            out.append((int(start), int(a) + 1))
            start = None
    return out


def luma(f: np.ndarray) -> np.ndarray:
    return f[:, :, :3].astype(np.float64) @ np.array([0.2126, 0.7152, 0.0722])


def compare(ours: np.ndarray, theirs: np.ndarray) -> dict:
    d = np.abs(ours[:, :, :3].astype(np.int32) - theirs[:, :, :3].astype(np.int32))
    lo, lt = luma(ours), luma(theirs)
    mo, mt = lo > 96, lt > 96
    union = (mo | mt).sum()
    out = {"mean_abs": round(float(d.mean()), 4), "over_48": int((d.max(axis=2) > 48).sum()),
           "ink_iou": round(float((mo & mt).sum() / union), 4) if union else None,
           "ink_ratio": round(float(lo.sum() / lt.sum()), 4) if lt.sum() else None, "shift_px": None}
    if lo.sum() and lt.sum():
        ys, xs = np.mgrid[0:lo.shape[0], 0:lo.shape[1]]
        c = lambda w: (float((xs * w).sum() / w.sum()), float((ys * w).sum() / w.sum()))  # noqa: E731
        (ox, oy), (tx, ty) = c(lo), c(lt)
        out["shift_px"] = [round(ox - tx, 3), round(oy - ty, 3)]
    return out


def band(ours: np.ndarray, theirs: np.ndarray, r0: int, r1: int, pad: int = 8, reach: int = 4) -> dict:
    out = {"rows": [r0, r1], **compare(ours[r0:r1], theirs[r0:r1])}
    a0, a1 = max(r0 - pad, 0), min(r1 + pad, ours.shape[0])
    best = None
    for dy in range(-reach, reach + 1):
        for dx in range(-reach, reach + 1):
            # the window's own rows wrap: its pad (wider than the reach) holds no other band's ink
            got = compare(np.roll(np.roll(ours[a0:a1], dy, axis=0), dx, axis=1), theirs[a0:a1])
            if got["ink_iou"] is not None and (best is None or got["ink_iou"] > best[0]["ink_iou"]):
                best = (got, [dx, dy])
    if best is not None:
        out["aligned_iou"], out["aligned_mean_abs"], out["aligned_by"] = best[0]["ink_iou"], best[0]["mean_abs"], best[1]
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--manim", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--renderer", choices=("gpu", "cpu"), default="gpu")
    a = ap.parse_args()
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    # /tmp, not $TMPDIR: the daemon's socket path must stay short (macOS allows 104 bytes).
    scratch = Path(tempfile.mkdtemp(prefix="pld-k3s14-", dir="/tmp"))
    runtime = scratch / "rt"
    runtime.mkdir(mode=0o700)
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache")}
    try:
        manim = manim_frames(Path(a.manim), scratch)
        theirs = {}
        for k in FRAMES:
            png = manim / f"S14_P14Solve{k:04d}.png"
            got = hashlib.sha256(png.read_bytes()).hexdigest()
            if got != MANIM_SHA256[k]:
                raise SystemExit(f"s14 statement: Manim's frame {k} is {got}, not the recorded {MANIM_SHA256[k]}")
            theirs[k] = measure.read_png(png)
        package = C.build(scratch / "pkg", env, True)
        render = C.render_gpu if a.renderer == "gpu" else C.render_cpu
        regions = bands(luma(theirs[0]) > 96)
        rows = []
        for k in FRAMES:
            png = scratch / f"ours-{k:04d}.png"
            render(package, k, png, env)
            ours = measure.read_png(png)
            C.preview(png, out / f"preview-{k:04d}.png")
            if k in (0, 20):
                shutil.copy(png, out / png.name)
                diff = np.abs(ours[:, :, :3].astype(np.int32) - theirs[k][:, :, :3].astype(np.int32)).max(axis=2)
                grey = np.clip(diff * 4, 0, 255).astype(np.uint8)
                measure.write_png(out / f"diff-{k:04d}.png", np.repeat(grey[:, :, None], 3, axis=2))
            row = {"frame": k, "whole": compare(ours, theirs[k]),
                   "bands": [band(ours, theirs[k], r0, r1) for r0, r1 in regions]}
            rows.append(row)
            w = row["whole"]
            print(f"s14 statement: frame {k:3d}: mean {w['mean_abs']}, over 48 {w['over_48']} px, "
                  f"ink IoU {w['ink_iou']}, bands IoU {[b['ink_iou'] for b in row['bands']]}, aligned "
                  f"{[b.get('aligned_iou') for b in row['bands']]}", flush=True)
        (out / "statement.json").write_text(json.dumps({
            "host": os.environ.get("PALLADION_GATE_HOST"), "renderer": a.renderer, "frames": rows,
            "bands": regions, "size": f"{measure.WIDTH}x{measure.HEIGHT}"}, indent=1) + "\n")
    finally:
        subprocess.run([str(C.BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(scratch, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
