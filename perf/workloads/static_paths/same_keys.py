"""The static path against the reference, frame by frame, on real packages: every frame's key
from `pld-ir keys` at 1 and 8 shutter steps, under PALLADION_SELF_CHECK=1, which realizes each
frame a second time with every shutter step evaluated in full (the reference path,
frame_snapshot.cpp) and aborts on a byte that differs; and the same keys with the self-check
off. Untimed: a check, not a measurement.

Packages: each scene of examples/SUPPORTED (built by its script's --build, through a daemon of
this run's own, PALLADION_RUNTIME_DIR), measure.py's W-math with one Transform, and any .pldn
named with --package. From a checkout root inside tools/env, with a release build:

    python3 perf/workloads/static_paths/same_keys.py [--pld-ir build/release/cpp/ir/pld-ir]
        [--no-examples] [--package <file.pldn>]...
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import measure  # noqa: E402  (w_math_morph, load)


def examples(out: Path, env: dict) -> tuple[dict[str, Path], list[str]]:
    built, failed = {}, []
    for line in (ROOT / "examples/SUPPORTED").read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        name, *flags = shlex.split(line)
        run = out / name
        cmd = [sys.executable, str(ROOT / "examples" / name / "scene.py"), "--build", *flags, "--out", str(run)]
        print("same_keys: $ " + shlex.join(cmd), flush=True)
        if subprocess.run(cmd, cwd=ROOT, env=env).returncode != 0:
            failed.append(name)
            continue
        built[name] = run / "scene.pldn"
    return built, failed


def keys(pld_ir: str, pldn: Path, steps: int, self_check: bool) -> subprocess.CompletedProcess:
    env = dict(os.environ, PALLADION_SELF_CHECK="1" if self_check else "0")
    return subprocess.run([pld_ir, "keys", str(pldn), "--steps", str(steps)], capture_output=True, text=True, env=env)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", default=str(ROOT / "build/release/cpp/ir/pld-ir"))
    ap.add_argument("--no-examples", action="store_true")
    ap.add_argument("--package", action="append", default=[], type=Path)
    a = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="pld-same-keys-") as d:
        tmp = Path(d)
        # The daemon's socket path has a short bound (about 100 bytes on macOS, whose temporary
        # directory is long): the runtime directory is a short one of this run's own under /tmp.
        runtime = Path(tempfile.mkdtemp(prefix="pld-sk-", dir="/tmp"))
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(runtime), PALLADION_CACHE_DIR=str(tmp / "cache"),
                   PYTHONPATH=str(ROOT / "python") + os.pathsep + os.environ.get("PYTHONPATH", ""))
        packages, failed = {}, []
        try:  # from here on this run's own daemon and runtime directory are cleaned up, whatever raises
            if not a.no_examples:
                packages, failed = examples(tmp / "examples", env)
            wire = tmp / "w_math_morph.wire"
            measure.w_math_morph(measure.load(ROOT / "cpp/ir/tests/py/bench_builder.py", "bench_builder")).write_wire(
                wire)
            packages["w_math_morph"] = tmp / "w_math_morph.pldn"
            subprocess.run([a.pld_ir, "build", str(wire), "-o", str(packages["w_math_morph"])], check=True,
                           capture_output=True)
            for p in a.package:
                packages[p.stem] = p
            for name, pldn in packages.items():
                for steps in (1, 8):
                    checked = keys(a.pld_ir, pldn, steps, True)
                    plain = keys(a.pld_ir, pldn, steps, False)
                    frames = len(checked.stdout.splitlines())
                    same = checked.returncode == 0 and plain.returncode == 0 and checked.stdout == plain.stdout
                    digest = hashlib.blake2b(checked.stdout.encode(), digest_size=16).hexdigest()
                    print(f"same_keys: {name} at {steps} steps: {frames} frames, "
                          f"{'same' if same else 'DIFFERENT'} (keys digest {digest})", flush=True)
                    if not same:
                        print(checked.stderr[-2000:] + plain.stderr[-2000:], flush=True)
                        failed.append(f"{name} at {steps} steps")
        finally:
            if not a.no_examples:  # this run's own daemon, at its own runtime directory
                subprocess.run([sys.executable, "-c", "from palladion.client import Client; Client().stop()"],
                               env=env, cwd=ROOT)
            shutil.rmtree(runtime, ignore_errors=True)
    for f in failed:
        print(f"same_keys: FAILED {f}", flush=True)
    print(f"same_keys: {'FAILED' if failed else 'passed'}: {len(packages)} packages checked at 1 and 8 steps",
          flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
