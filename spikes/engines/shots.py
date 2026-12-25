"""Finished 1080p videos of the C11 shots by how the encoder's sessions share NVENC's engines: seconds and bytes.

  python3 spikes/engines/shots.py packages OUT [SHOT ...]      builds them (no GPU)
  python3 spikes/engines/shots.py times OUT ARMS [SHOT ...]    a daemon for each arm, there and back; the first video of each
                                                               shot is thrown away. ARMS: names below, or folders of another build's palladiond and palladion, comma between."""
import json, os, re, shutil, statistics, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build/release/bin"
LIBRARY = ("tangent four_shapes worked linearity formula row_swap recap unit_circle area_scale mvt gears "
           "physics squeeze flask standing_wave tetrahedron experiment projectile thin_film impulse").split()
UNSEEN = "vector_spaces rotation accumulation fourier orbits forces cats kirchhoff saddle ivt hub_gear reading_room container_port".split()
SIZE = ["--size", os.environ["SIZE"]] if "SIZE" in os.environ else []
ARMS = {  # the trial build's switches
    # how the encoder's inputs lie (docs/doperpowers/plans/2026-12-26-c12-n4-blocks.md): in rows as the 51st, cells in blocks and
    # whole pictures from the surface, all in blocks
    "rows": {"PLD_IN": "rows"}, "cells": {"PLD_IN": "cells"}, "blocks": {}, "tall": {"PLD_IN": "tall"},
    "whole": {"PLD_STRIP_BELOW": "0"},  # two encoders, no strips
    "now": {},                          # two encoders, a session of whole pictures on one engine each
    "one": {"PLD_ONE": "1", "PLD_SPLIT": "1"},  # one encoder, whole pictures split over both engines, as at 4K
    "one10": {"PLD_ONE": "1", "PLD_SPLIT": "1", "PLD_STRIP_BELOW": "10"},
    "onewhole": {"PLD_ONE": "1", "PLD_SPLIT": "1", "PLD_STRIP_BELOW": "0"},
    "two": {"PLD_SPLIT": "1"},                  # two encoders, both split
    **{f"two{n}": {"PLD_SPLIT": "1", "PLD_STRIP_BELOW": n} for n in ("0", "7", "8", "10", "11", "12")},  # and the choice's limit
    "four": {"PLD_FOUR": "1"},  # 4K with two encoders, which the driver splits by itself
    **{f"four{n}": {"PLD_FOUR": "1", "PLD_STRIP_BELOW": n} for n in ("8", "9", "10")},
}


def packages(out, shots):
    os.environ["PALLADION_DAEMON"] = str(BIN / "palladiond")
    sys.path[:0] = [str(ROOT / "python"), str(ROOT / "cpp/render/source/tests"), str(ROOT / "perf/c11")]
    import suite, video
    native = {name: variant for variant, name in suite.NATIVE_CUTS.items()}
    for name in shots:
        if (out / f"{name}.pldn").exists():
            continue
        with tempfile.TemporaryDirectory(dir=out) as at:
            if name in UNSEEN:
                env = {**os.environ, "PALLADION_RUNTIME_DIR": at, "PALLADION_CACHE_DIR": at + "/cache", "PYTHONPATH": str(ROOT / "python")}
                done = subprocess.run([sys.executable, ROOT / "perf/c11/unseen/1" / name / "scene.py", "--build", "--out", at + "/out"],
                                      env=env, cwd=ROOT, capture_output=True, text=True)
                subprocess.run([BIN / "palladion", "daemon", "stop"], env=env, capture_output=True)
                parts = sorted(Path(at).glob("out/*/scene.*.pldn"))  # a film of several packages
                for part in parts:
                    shutil.move(part, out / f"{name}-{part.parent.name}.pldn")
                    print(f"{name}-{part.parent.name}", flush=True)
                if parts:
                    continue
                made = Path(at) / "out/scene.pldn"
                if not made.exists():
                    print(name, "FAILED", done.stderr[-400:], flush=True)
                    continue
            else:
                made = video.build_packages([native.get(name, name)], Path(at))[native.get(name, name)]["path"]
            shutil.move(made, out / f"{name}.pldn")
            print(name, flush=True)


def times(out, arms, shots):
    rows = {}
    for turn, arm in enumerate(arms + arms[::-1]):
        runtime = Path(tempfile.mkdtemp(prefix="pld-try-", dir=out))
        env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_DAEMON": str(BIN / "palladiond"),
               "PALLADION_CACHE_DIR": str(runtime / "cache"), **ARMS.get(arm, {})}
        tool = BIN / "palladion"
        if arm not in ARMS:
            tool, env["PALLADION_DAEMON"] = Path(arm).resolve() / "palladion", str(Path(arm).resolve() / "palladiond")
        try:
            for name in shots:
                row = rows.setdefault((name, arm), dict(s=[]))
                for i in range(3 if turn < len(arms) else 2):
                    at = runtime / "v.mp4"
                    p = subprocess.run([tool, "master", out / f"{name}.pldn", "--preset", "master-1080p", *SIZE, "--no-cache", "--out", at, "--json"],
                                       env=env, capture_output=True, text=True)
                    if p.returncode:
                        print(name, arm, "FAILED", p.stderr[-600:], flush=True)
                        break
                    e = json.loads(p.stdout)["encode"]
                    if i:
                        row["s"].append(e["job_seconds"] - e["plan_seconds"])
                    row.update(bytes=at.stat().st_size, frames=e["frames"], chunks=e["chunks"])
                log = "".join(f.read_text(errors="replace") for f in runtime.rglob("*.log"))
                row["said"] = re.findall(r"trial: (.*)", log)[-1 if arm.startswith("one") else -2:]
        finally:
            subprocess.run([tool, "daemon", "stop"], env=env, capture_output=True)
            shutil.rmtree(runtime, ignore_errors=True)
    (out / "times.json").write_text(json.dumps([dict(name=k[0], arm=k[1], **v) for k, v in rows.items()]))
    print("shot frames chunks |", " ".join(arms), "s |", "bytes against the first |", f"what {arms[1 % len(arms)]}'s encoders did")
    total, size = dict.fromkeys(arms, 0.0), dict.fromkeys(arms, 0)
    for name in shots:
        r = [rows[name, a] for a in arms]
        if not all(x["s"] for x in r):
            continue
        t = [statistics.median(x["s"]) for x in r]
        for a, x, y in zip(arms, r, t):
            total[a] += y
            size[a] += x["bytes"]
        print(f"{name} {r[0]['frames']} {r[0]['chunks']} |", " ".join(f"{x:.3f}" for x in t), "|", " ".join(f"{x['bytes'] / r[0]['bytes']:.2f}" for x in r), "|",
              " / ".join(r[1 % len(r)]["said"]), flush=True)
    print("all |", " ".join(f"{total[a]:.2f}" for a in arms), "|", " ".join(f"{size[a] / size[arms[0]]:.3f}" for a in arms))


if __name__ == "__main__":
    out = Path(sys.argv[2]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if sys.argv[1] == "packages":
        packages(out, sys.argv[3:] or LIBRARY + UNSEEN)
    else:
        times(out, sys.argv[3].split(","), sys.argv[4:] or LIBRARY + UNSEEN)
