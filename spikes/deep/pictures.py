"""Real scenes' frames at 16 bits a channel (R'G'B', sRGB-encoded, before any output rounding).

    python3 spikes/deep/pictures.py OUT WIDTH HEIGHT SHOT:FIRST:COUNT ...

rgba8Word (shaders/loop/output_codes.slang) gives the high or the low byte of the encoded value by DEEP_HALF; this builds
pld-source-runs once with each, runs both, and joins them: OUT/SHOT.rgb48 is COUNT frames of WIDTH x HEIGHT x 3 uint16.
"""
import os, pathlib, re, shutil, subprocess, sys
import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "cpp/render/source/tests"), str(ROOT / "perf/c11")]
import video  # noqa: E402

out, (w, h) = pathlib.Path(sys.argv[1]).resolve(), map(int, sys.argv[2:4])
out.mkdir(parents=True, exist_ok=True)
asks = [a.split(":") for a in sys.argv[4:]]
packages = video.build_packages([a[0] for a in asks], out)
shader = ROOT / "shaders/loop/output_codes.slang"
text = shader.read_text()
for half in (0, 1):
    shader.write_text(re.sub(r"#define DEEP_HALF \d", f"#define DEEP_HALF {half}", text))
    log = subprocess.run(["cmake", "--build", "--preset", "release", "-j", "12", "--target", "pld-source-runs"], cwd=ROOT, capture_output=True, text=True)
    if log.returncode:
        sys.exit(log.stdout[-3000:])
    shutil.copy(ROOT / "build/release/bin/pld-source-runs", out / f"runs{half}")
shader.write_text(text)
for shot, first, count in asks:
    halves = []
    for half in (0, 1):
        raw = out / f"{shot}.{half}"
        r = subprocess.run([out / f"runs{half}", packages[shot]["path"], str(w), str(h), "1", first, count, raw], capture_output=True, text=True,
                           env=dict(os.environ, PALLADION_GPU_ADAPTER="NVIDIA"))
        if r.returncode:
            sys.exit(f"{shot}: {r.stdout[-800:]} {r.stderr[-1500:]}")
        halves.append(np.fromfile(raw, np.uint8).reshape(-1, h, w, 4)[..., :3])
        raw.unlink()
    deep = halves[0] | halves[1].astype(np.uint16) << 8
    deep.tofile(out / f"{shot}.rgb48")
    print(shot, deep.shape, deep.min(), deep.max(), flush=True)
