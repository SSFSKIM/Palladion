"""For each shot of the maths and science aims (below-package design, "Aims by subject"): which rows and columns of its
1080p pictures change, from the loop's own lists and from its pixels, and where `palladion master` cuts it into chunks.
Untimed; needs a GPU. python3 spikes/strips1080/collect.py OUT [SHOT ...]"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "python"), str(ROOT / "cpp/render/source/tests"), str(ROOT / "perf/c11")]
import suite  # noqa: E402
import video  # noqa: E402

MATHS = "tangent four_shapes worked linearity formula row_swap recap unit_circle area_scale mvt gears".split()
SCIENCE = "physics squeeze flask standing_wave tetrahedron experiment projectile thin_film impulse".split()
BIN = ROOT / "build/release/bin"


def main():
    out = Path(sys.argv[1]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    native = {name: variant for variant, name in suite.NATIVE_CUTS.items()}
    runtime = tempfile.mkdtemp(prefix="pld-rows-", dir="/tmp")
    env = {**os.environ, "PALLADION_RUNTIME_DIR": runtime, "PALLADION_DAEMON": str(BIN / "palladiond"), "PALLADION_CACHE_DIR": runtime + "/cache"}
    try:
        for name in sys.argv[2:] or MATHS + SCIENCE:
            at = out / name
            if (at / "shot.json").exists():
                continue
            at.mkdir(exist_ok=True)
            source = native.get(name, name)
            made = video.build_packages([source], at)[source]
            small = at / "small.mkv"
            subprocess.run([BIN / "palladion", "master", made["path"], "--size", "320x180", "--sink", "readback", "--no-cache", "--out", small],
                           env=env, check=True, capture_output=True)
            chunks = [c["first"] for c in json.loads(Path(f"{small}.json").read_text())["chunks"]]
            small.unlink()
            with (at / "log").open("w") as log:
                done = subprocess.run([BIN / "pld-source-2d", made["path"], at / "run.json", str(len(made["keys"])), "1920", "1080", "verify",
                                       "hardware", "16", "26", "4", "1", "coverage2d", "runs"], stdout=log, stderr=log,
                                      env={**os.environ, "PLD_ROWS": "1", "PLD_ROWS_DUMP": str(at / "rows")})
            if done.returncode:
                print(name, "FAILED", (at / "log").read_text()[-300:], flush=True)
                continue
            (at / "shot.json").write_text(json.dumps(dict(name=name, frames=len(made["keys"]), fps=made["fps"], chunks=chunks,
                                                          subject="maths" if name in MATHS else "science")))
            print(name, made["fps"], "fps", len(chunks), "chunks", flush=True)
    finally:
        subprocess.run([BIN / "palladion", "daemon", "stop"], env=env, capture_output=True)


if __name__ == "__main__":
    main()
