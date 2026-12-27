"""The `examples` gate job: run every scene listed in examples/SUPPORTED, and on Linux those of SUPPORTED_VULKAN (C1 FD2).

Each non-comment line names a directory under examples/, optionally followed by flags for its
script; the script runs as
`python3 examples/<dir>/scene.py --all --preset <preset> [flags] --out <scratch>`.

The run's output goes to a scratch directory on the host, never to `--out`: the gate fetches
`--out` from every host, and raw frames (about 8 MiB each at 1080p) have no reader there.
`--out/<dir>` keeps what a reader needs: the run's report, lint, layout dump, package, contact
sheet and frame manifest. A scene whose directory holds picks.json has its entity-id checks run
on the result (`examples/tools/picks.py`), their outcome kept as picks.json.

Each scene's `--out/<dir>` is this job's alone and replaced whole by every run: a directory
holding files without the marker an earlier run wrote is refused before anything runs, and
nothing is deleted; so is a SUPPORTED entry that is not one directory directly under examples/,
or two entries naming one directory. So is an `--out` that is examples/, lies inside it or contains it, since the
results would land on the checked-in files. Nothing is published until every scene has run:
the selected files are measured in scratch, and only when they fit under ARTIFACT_CAP beside
what `--out` already holds are they copied out; otherwise each scene's directory gets a short
summary of what was left unpublished (printed to the log instead where even that would not
fit) and the job fails, so the artifacts cannot grow back
unnoticed. A scratch directory is removed once the whole job, size cap included, has passed; on
a failure it is kept, its path printed before the scene runs.
"""

import argparse
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARTIFACT_CAP = 128 * 2**20  # bytes --out may hold when the job ends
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


MARKER = ".palladion-examples"  # written into each scene directory this job makes under --out


def claimable(d: Path) -> bool:
    """Whether `d` may be replaced: absent, an empty directory, or one this job made (its marker)."""
    if d.is_symlink() or (d.exists() and not d.is_dir()):
        return False
    return not d.is_dir() or not any(d.iterdir()) or (d / MARKER).is_file()


def claim(d: Path) -> None:
    """Empties `d`, which `claimable` passed, and marks it this job's."""
    if d.is_dir():
        shutil.rmtree(d)
    d.mkdir(parents=True)
    (d / MARKER).write_text("made by tools/lib/run_examples.py; replaced whole by its next run\n")


def selected(run: Path) -> list[Path]:
    """The files of a run's output directory a reader needs (KEPT), never a raw frame."""
    return sorted({f for pattern in KEPT for f in run.glob(pattern) if f.is_file() and not f.is_symlink()})


def compact_sheet(png: bytes) -> bytes:
    """A daemon sheet (cpp/daemon/jobs/src/png.cpp: one IDAT, packed only by what costs almost nothing)
    repacked at zlib level 3, scanlines and every other chunk unchanged; any other PNG, or one that
    does not check, is returned as it is. The daemon writes for speed; the gate transfers this job's
    --out from every host, so the job packs what it keeps."""
    header = 8 + 12 + 13  # the signature and the IHDR chunk
    if not png.startswith(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR") or png[header + 4:header + 8] != b"IDAT":
        return png
    size = int.from_bytes(png[header:header + 4], "big")
    end = header + 8 + size
    if len(png) != end + 4 + 12 or png[end + 8:end + 12] != b"IEND":
        return png
    if zlib.crc32(png[header + 4:end]) != int.from_bytes(png[end:end + 4], "big"):
        return png
    try:
        packed = zlib.compress(zlib.decompress(png[header + 8:end]), level=3)
    except zlib.error:
        return png
    if len(packed) >= size:
        return png
    chunk = b"IDAT" + packed
    return png[:header] + len(packed).to_bytes(4, "big") + chunk + zlib.crc32(chunk).to_bytes(4, "big") + png[end + 4:]


def artifact_bytes(out: Path) -> int:
    return sum(f.stat().st_size for f in out.rglob("*") if f.is_file() and not f.is_symlink())


def overlaps(out: Path, examples: Path) -> bool:
    """Whether `out` is `examples`, lies inside it or contains it, by filesystem identity (a path
    that differs only in case names the same directory on a case-insensitive filesystem)."""
    first = out
    while not first.exists() and first != first.parent:
        first = first.parent
    if any(os.path.samefile(d, examples) for d in (first, *first.parents)):
        return True  # out is examples or lies inside it
    return out.exists() and any(os.path.samefile(out, d) for d in (examples, *examples.parents))


def bad_name(name: str) -> bool:
    """Whether a SUPPORTED entry fails to name one direct child of examples/."""
    return name in ("", ".", "..") or "/" in name or "\\" in name or Path(name).is_absolute()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--preset", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    out_root = Path(a.out).resolve()
    examples = (ROOT / "examples").resolve()
    if overlaps(out_root, examples):
        print(f"examples: --out {out_root} overlaps {examples}: the results would replace checked-in files; "
              "name a directory outside it", flush=True)
        return 2
    listed = scenes(ROOT / "examples/SUPPORTED")
    if sys.platform == "linux" and (alone := ROOT / "examples/SUPPORTED_VULKAN").is_file():
        listed += scenes(alone)
    names = [name for name, _ in listed]
    bad = [n for n in names if bad_name(n)]
    if bad:
        print(f"examples: examples/SUPPORTED names {', '.join(map(repr, bad))}: each entry is one directory "
              "directly under examples/, with no '/', '..' or absolute path", flush=True)
        return 2
    folded = [n.casefold() for n in names]  # one directory on a case-insensitive filesystem
    twice = sorted({n for n in names if folded.count(n.casefold()) > 1})
    if twice:
        print(f"examples: listed twice in examples/SUPPORTED: {', '.join(twice)}; each scene has one artifact "
              "directory", flush=True)
        return 2
    refused = [out_root / n for n in names if not claimable(out_root / n)]
    if refused:
        for d in refused:
            print(f"examples: {d} holds files and no {MARKER} marker, so this job did not make it; nothing was "
                  "deleted (name another --out)", flush=True)
        return 2
    for n in names:
        claim(out_root / n)

    failed, scratches, runs = [], [], {}
    for name, flags in listed:
        script = ROOT / "examples" / name / "scene.py"
        scratch = Path(tempfile.mkdtemp(prefix=f"pld-examples-{name}-")).resolve()
        scratches.append(scratch)
        if scratch == out_root or out_root in scratch.parents:
            print(f"examples: the scratch directory {scratch} is inside --out: set TMPDIR elsewhere", flush=True)
            return 2
        run = runs[name] = scratch / name
        cmd = [sys.executable, str(script), "--all", "--preset", a.preset, *flags, "--out", str(run)]
        print(f"examples: {name}: output in {scratch}, removed if the job passes", flush=True)
        print("examples: $ " + shlex.join(cmd), flush=True)
        # The frame cache in the scratch directory: a checkout's own would gain every commit's
        # frames (each build has its own render epoch) on every run.
        env = {**os.environ, "PALLADION_CACHE_DIR": str(scratch / "cache")}
        if not script.is_file() or subprocess.run(cmd, cwd=ROOT, env=env).returncode != 0:
            failed.append(name)
        elif (ROOT / "examples" / name / "picks.json").is_file():
            picks = [sys.executable, str(ROOT / "examples/tools/picks.py"), str(run),
                     str(ROOT / "examples" / name / "picks.json")]
            if subprocess.run(picks, cwd=ROOT).returncode != 0:
                failed.append(name)

    # The whole job's selection, measured in scratch, against the room --out has left; sheets are
    # packed in scratch first (compact_sheet), after every check that reads them has run.
    picked = {name: selected(run) for name, run in runs.items()}
    for f in (f for files in picked.values() for f in files if f.name.endswith(".sheet.png")):
        f.write_bytes(compact_sheet(f.read_bytes()))
    size = (artifact_bytes(out_root) if out_root.exists() else 0) + sum(f.stat().st_size for files in picked.values() for f in files)
    fits = size <= ARTIFACT_CAP
    summaries = {name: json.dumps({"reason": f"the job's artifacts ({size} bytes) exceed the cap ({ARTIFACT_CAP} bytes)",
                                   "files": {f.name: f.stat().st_size for f in files}}, indent=2) + "\n"
                 for name, files in picked.items()}
    # Where even the summaries would not fit, they go to the job's log instead.
    held = artifact_bytes(out_root) if out_root.exists() else 0
    summaries_fit = held + sum(len(t.encode()) for t in summaries.values()) <= ARTIFACT_CAP
    for name, files in picked.items():
        dest = out_root / name
        if fits:
            for f in files:
                shutil.copy(f, dest / f.name)
        elif summaries_fit:
            (dest / "unpublished.json").write_text(summaries[name])
        else:
            print(f"examples: {name}: unpublished (no room for its summary under --out):\n{summaries[name]}",
                  end="", flush=True)
    print(f"examples: {len(listed) - len(failed)} of {len(listed)} scenes passed; "
          f"{size / 2**20:.1f} MiB of artifacts (cap {ARTIFACT_CAP // 2**20} MiB)"
          f"{'' if fits else ', none published'}", flush=True)
    for n in failed:
        print(f"examples: FAILED {n}", flush=True)
    ok = not failed
    if not fits:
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
