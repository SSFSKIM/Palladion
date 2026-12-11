"""K6.h's member of `xbackend` (C1 FD15): text on turning in-world cards, every frame, Metal against
Vulkan under `xbackend-3d` (colour and entity ids).

    python3 perf/tools/cardtie/card_xbackend.py render --out DIR       # on the mini (Metal)
    python3 perf/tools/cardtie/card_xbackend.py compare MAC_DIR --out DIR   # on the L4 (Vulkan)

`render` builds coverage_card.py's package in this run (a built package is never stored: the next
schema version refuses it), renders all its frames with the CLI's preview preset at 640x360 (no cache,
no reuse, entity ids, in a private runtime directory whose daemon it stops), and leaves in DIR (new or
empty: nothing in it is deleted) the
package (coverage_card.pldn), the frames as one compressed array file (frames.npz: rgba, entity) and
manifest.json (frame count, size, device). The package is what crosses hosts (root I3). DIR stays under
the gate's 64 MiB artifact cap by compression: the frames are mostly the black background, about 3 MiB
in all; over CAP_BYTES the job fails rather than lose its frames.

`compare` renders MAC_DIR's package here the same way and compares every frame pair with K4's
pld-compare (`image ... --profile xbackend-3d --entity`), requiring the reference from Metal, this
render from Vulkan and the same frame count; it writes DIR/card-xbackend.json and exits 0 when every
frame passes.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
BIN = ROOT / "build" / "release" / "bin"
W, H = 640, 360
CAP_BYTES = 48 << 20  # under the gate's 64 MiB per node


def runtime_dir() -> tempfile.TemporaryDirectory:
    """A private runtime directory under /tmp: the daemon's socket path must stay under the 103 bytes a
    client accepts, which a macOS per-user temporary directory's path can exceed."""
    return tempfile.TemporaryDirectory(prefix="pld-cx-", dir="/tmp")


def render(package: Path, scratch: Path) -> tuple[np.ndarray, np.ndarray, str]:
    """Every frame of `package`: (rgba [n,H,W,4] uint8, entity [n,H,W] uint32, device)."""
    rtd = runtime_dir()
    env = dict(os.environ, PALLADION_RUNTIME_DIR=rtd.name)
    out = scratch / "r"
    try:
        q = subprocess.run([str(BIN / "palladion"), "render", str(package), "--preset", "preview", "--size", f"{W}x{H}",
                            "--entity", "--no-cache", "--no-reuse", "--out", str(out)], cwd="/", env=env,
                           capture_output=True, text=True)
        if q.returncode != 0:
            raise RuntimeError(f"palladion render exited {q.returncode}: {q.stderr.strip()[-2000:]}")
        device = json.loads((out / "frames.json").read_text())["device"]
        files = sorted((out / "frames").glob("*.rgba"))
        rgba = np.stack([np.frombuffer(f.read_bytes(), np.uint8).reshape(H, W, 4) for f in files])
        ent = np.stack([np.frombuffer(f.with_suffix(".entity").read_bytes(), "<u4").reshape(H, W) for f in files])
        return rgba, ent, device
    finally:
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], cwd="/", env=env, capture_output=True)
        shutil.rmtree(out, ignore_errors=True)
        rtd.cleanup()


def cmd_render(a) -> int:
    out = Path(a.out).resolve()
    if out.exists() and any(out.iterdir()):
        print(f"card-xbackend: {out} is not empty; give a new directory", file=sys.stderr)
        return 1
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="card-xbackend-") as tmp, runtime_dir() as rt:
        tmp = Path(tmp)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=rt)
        b = subprocess.run([sys.executable, str(ROOT / "perf/tools/cardtie/coverage_card.py"), "--build", "--size", f"{W}x{H}",
                            "--out", str(tmp / "pkg")], env=env, capture_output=True, text=True)
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], cwd="/", env=env, capture_output=True)
        if b.returncode != 0:
            print(b.stdout[-2000:], b.stderr[-2000:], file=sys.stderr)
            return 1
        shutil.copy(tmp / "pkg" / "coverage_card.pldn", out / "coverage_card.pldn")
        rgba, ent, device = render(out / "coverage_card.pldn", tmp)
    np.savez_compressed(out / "frames.npz", rgba=rgba, entity=ent)
    (out / "manifest.json").write_text(json.dumps({"format": "palladion.card-xbackend/1", "frames": int(len(rgba)),
                                                   "size": [W, H], "device": device}, indent=2) + "\n")
    size = sum(p.stat().st_size for p in out.iterdir())
    print(f"card-xbackend: {len(rgba)} frames on {device}, {size / 2**20:.1f} MiB of artifacts")
    if size > CAP_BYTES:
        print(f"card-xbackend: the artifacts ({size} bytes) are over {CAP_BYTES}", file=sys.stderr)
        return 1
    return 0


def cmd_compare(a) -> int:
    mac, out = Path(a.mac).resolve(), Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    report: dict = {"failures": [], "frames": []}
    m = json.loads((mac / "manifest.json").read_text())
    with np.load(mac / "frames.npz") as z:  # each member inflated once, not once a frame
        ref = {"rgba": z["rgba"], "entity": z["entity"]}
    if not str(m.get("device", "")).startswith("metal"):
        report["failures"].append(f"the reference was rendered on {m.get('device')!r}, not Metal")
    with tempfile.TemporaryDirectory(prefix="card-xbackend-") as tmp:
        tmp = Path(tmp)
        rgba, ent, device = render(mac / "coverage_card.pldn", tmp)
        report["device"] = device
        if not device.startswith("vulkan"):
            report["failures"].append(f"this render ran on {device!r}, not Vulkan")
        if len(rgba) != m["frames"] or len(ref["rgba"]) != m["frames"]:
            report["failures"].append(f"frame counts: manifest {m['frames']}, reference {len(ref['rgba'])}, here {len(rgba)}")
        for n in range(min(len(rgba), len(ref["rgba"]))):
            files = {}
            for side, (c, e) in {"mac": (ref["rgba"][n], ref["entity"][n]), "here": (rgba[n], ent[n])}.items():
                files[side] = (tmp / f"{side}.rgba", tmp / f"{side}.entity")
                files[side][0].write_bytes(np.ascontiguousarray(c).tobytes())
                files[side][1].write_bytes(np.ascontiguousarray(e).astype("<u4").tobytes())
            j = tmp / "c.json"
            q = subprocess.run([str(BIN / "pld-compare"), "image", str(files["mac"][0]), str(files["here"][0]), "--size", f"{W}x{H}",
                                "--profile", "xbackend-3d", "--entity", str(files["mac"][1]), str(files["here"][1]),
                                "--json", str(j)], capture_output=True, text=True)
            row = {"frame": n, "pass": q.returncode == 0}
            if j.is_file():
                row["report"] = json.loads(j.read_text())
            if q.returncode != 0:
                row["why"] = (q.stdout + q.stderr).strip()[-500:]
            report["frames"].append(row)
    failed = [r["frame"] for r in report["frames"] if not r["pass"]]
    if failed:
        report["failures"].append(f"frames beyond xbackend-3d: {failed}")
    report["pass"] = not report["failures"]
    (out / "card-xbackend.json").write_text(json.dumps(report, indent=1) + "\n")
    print(f"card-xbackend: {len(report['frames'])} frames compared, {len(failed)} beyond xbackend-3d"
          + "".join(f"\n  {f}" for f in report["failures"]))
    return 0 if report["pass"] else 1


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("render")
    r.add_argument("--out", required=True)
    c = sub.add_parser("compare")
    c.add_argument("mac")
    c.add_argument("--out", required=True)
    a = ap.parse_args()
    return cmd_render(a) if a.cmd == "render" else cmd_compare(a)


if __name__ == "__main__":
    sys.exit(main())
