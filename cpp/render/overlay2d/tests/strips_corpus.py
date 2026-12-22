"""The adapter's standing proof over the supported scenes (C12 N4's 2D nodes, D4): every scene of
examples/SUPPORTED is built into a package as the examples job builds it (its script with
`--build --size <its size>`, which runs the daemon's build job: no GPU), and every frame of it is
compared by `pld-overlay2d-strips` under one shutter step and under eight, at every wide-tile width.
--strips-every N compares every frame's display lists instead, and the strips of one frame in N at one width;
--every N reads one frame in N.

  python3 cpp/render/overlay2d/tests/strips_corpus.py --out <dir> [--build build/release] [--steps 1,8]
       [--strips-every N] [--every N]

Packages stay in <dir> (scratch; never committed). The daemon runs in the gate's per-run
PALLADION_RUNTIME_DIR when one is set, else in a private short directory under /tmp (removed at the end):
a socket path under a long <dir> passes macOS's 104-byte limit. It ends itself 30 s after its last job. A scene whose speech is not in the
local blob store (its build refuses with UNMATERIALIZED_SPEECH_DURATION or LOCK_BLOB_MISSING) is reported and skipped,
by name; with --require-all it fails the run. With --packages-only the scenes are built and nothing is compared. Prints the tool's JSON lines and exits non-zero when
any line is not ok.
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]


def supported():
    for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        name, *flags = line.split()
        size = "640x360"
        if "--size" in flags:
            size = flags[flags.index("--size") + 1]
        yield name, size


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default="build/release")
    ap.add_argument("--out", required=True)
    ap.add_argument("--steps", default="1,8")
    ap.add_argument("--widths", default="8,16,32,64")
    ap.add_argument("--strips-every", type=int, default=0)
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--require-all", action="store_true")
    ap.add_argument("--packages-only", action="store_true")
    a = ap.parse_args()
    build = (ROOT / a.build).resolve()
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    gate_rt = os.environ.get("PALLADION_RUNTIME_DIR")
    rt = Path(gate_rt) if gate_rt else Path(tempfile.mkdtemp(prefix="pld-n4-", dir="/tmp"))
    tool = build / "bin" / "pld-overlay2d-strips"
    pld_ir = build / "cpp" / "ir" / "pld-ir"  # the build's timing solve (python/palladion/timeline/solve.py)
    # The build's own daemon (a sanitize build's under unit-sanitize), unless PALLADION_DAEMON names one.
    # A relative override is resolved against ROOT, where the scene subprocesses run, and passed to them absolute.
    daemon = Path(os.environ.get("PALLADION_DAEMON") or build / "bin" / "palladiond")
    if not daemon.is_absolute():
        daemon = (ROOT / daemon).resolve()
    for exe in (pld_ir, daemon) if a.packages_only else (tool, pld_ir, daemon):
        if not exe.is_file():
            print(f"strips_corpus: no {exe.name} in {build}: build it first", file=sys.stderr)
            return 2
    env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_DAEMON_IDLE_EXIT="30", PALLADION_PLD_IR=str(pld_ir),
               PALLADION_DAEMON=str(daemon))
    ok, skipped = True, []
    for name, size in supported():
        dest = out / name
        r = subprocess.run([sys.executable, str(ROOT / "examples" / name / "scene.py"), "--build", "--size", size,
                            "--out", str(dest)], cwd=ROOT, env=env, capture_output=True, text=True)
        if r.returncode != 0:
            said = r.stderr + r.stdout
            if "UNMATERIALIZED_SPEECH_DURATION" in said or "LOCK_BLOB_MISSING" in said:
                skipped.append(name)
                print(f'{{"scene": "{name}", "skipped": "its speech is not in the local blob store"}}', flush=True)
                continue
            print(f'{{"scene": "{name}", "error": "its build failed"}}', flush=True)
            sys.stderr.write(r.stderr[-4000:])
            ok = False
            continue
        if a.packages_only:
            print(f'{{"scene": "{name}", "compared": false}}', flush=True)
            continue
        r = subprocess.run([str(tool), "--steps", a.steps, "--widths", a.widths, "--size", size, "--every", str(a.every),
                            *(["--strips-every", str(a.strips_every)] if a.strips_every else []), str(dest / "scene.pldn")])
        ok &= r.returncode == 0
    if not gate_rt:
        shutil.rmtree(rt, ignore_errors=True)
    if skipped and a.require_all:
        print(f'{{"require_all": "failed", "skipped": "{",".join(skipped)}"}}', flush=True)
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
