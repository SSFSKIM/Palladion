"""The `examples` gate job: run every scene listed in examples/SUPPORTED (C1 FD2).

Each non-comment line names a directory under examples/, optionally followed by flags for its
script; the script runs as
`python3 examples/<dir>/scene.py --all --preset <preset> [flags] --out <scratch>`.

The run's output goes to a scratch directory on the host, never to `--out`: the gate fetches
`--out` from every host, and raw frames (about 8 MiB each at 1080p) have no reader there.
`--out/<dir>` keeps what a reader needs: the run's report, lint, layout dump, package, contact
sheet and frame manifest. A scene whose directory holds picks.json has its entity-id checks run
on the result (`examples/tools/picks.py`), their outcome kept as picks.json. A scratch directory is removed once the whole job, size cap included,
has passed; on a failure it is kept, its path printed before the scene runs. An `--out` over
ARTIFACT_CAP fails the job, so the artifacts cannot grow back unnoticed.
"""

import argparse
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARTIFACT_CAP = 64 * 2**20  # bytes --out may hold when the job ends
KEPT = ("report.json", "requests.json", "frames.json", "picks.json", "*.pldn", "*.lint.json", "*.layout.json", "*.sheet.png",
        "*.sheet.png.json")  # of a run's output directory; never a raw frame


def scenes(listing: Path) -> list[tuple[str, list[str]]]:
    """Each listed scene's directory name and the flags its line gives."""
    out = []
    for line in listing.read_text().splitlines():
        words = shlex.split(line.split("#", 1)[0])
        if words:
            out.append((words[0], words[1:]))
    return out


def keep(run: Path, dest: Path) -> None:
    for f in sorted({f for pattern in KEPT for f in run.glob(pattern) if f.is_file()}):
        dest.mkdir(parents=True, exist_ok=True)
        shutil.copy(f, dest / f.name)


def artifact_bytes(out: Path) -> int:
    return sum(f.stat().st_size for f in out.rglob("*") if f.is_file() and not f.is_symlink())


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--preset", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    out_root = Path(a.out).resolve()
    listed = scenes(ROOT / "examples/SUPPORTED")
    failed, scratches = [], []
    for name, flags in listed:
        script = ROOT / "examples" / name / "scene.py"
        scratch = Path(tempfile.mkdtemp(prefix=f"pld-examples-{name}-")).resolve()
        scratches.append(scratch)
        if scratch == out_root or out_root in scratch.parents:
            print(f"examples: the scratch directory {scratch} is inside --out: set TMPDIR elsewhere", flush=True)
            return 2
        run = scratch / name
        cmd = [sys.executable, str(script), "--all", "--preset", a.preset, *flags, "--out", str(run)]
        print(f"examples: {name}: output in {scratch}, removed if the job passes", flush=True)
        print("examples: $ " + shlex.join(cmd), flush=True)
        if not script.is_file() or subprocess.run(cmd, cwd=ROOT).returncode != 0:
            failed.append(name)
        elif (ROOT / "examples" / name / "picks.json").is_file():
            picks = [sys.executable, str(ROOT / "examples/tools/picks.py"), str(run),
                     str(ROOT / "examples" / name / "picks.json")]
            if subprocess.run(picks, cwd=ROOT).returncode != 0:
                failed.append(name)
        keep(run, out_root / name)
    size = artifact_bytes(out_root) if out_root.exists() else 0
    print(f"examples: {len(listed) - len(failed)} of {len(listed)} scenes passed; "
          f"{size / 2**20:.1f} MiB of artifacts (cap {ARTIFACT_CAP // 2**20} MiB)", flush=True)
    for n in failed:
        print(f"examples: FAILED {n}", flush=True)
    ok = not failed
    if size > ARTIFACT_CAP:
        print("examples: FAILED: the artifacts exceed the cap; raw frames belong in the scratch directory", flush=True)
        ok = False
    for scratch in scratches:
        if ok:
            shutil.rmtree(scratch)
        else:
            print(f"examples: output kept in {scratch}", flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
