"""cube_shell and volume at 4K, one step, on the device: GPU ms a frame (pld-first-3d).  python3 glass.py OUT"""
import json, os, statistics as st, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[3]; sys.path.insert(0, str(ROOT / "cpp/render/source/tests"))
import draws  # noqa: E402
out = Path(sys.argv[1]).resolve(); (out / "p").mkdir(parents=True, exist_ok=True)
env = dict(os.environ, PALLADION_SELF_CHECK="0", VK_LOADER_LAYERS_DISABLE="~implicit~"); rows = []
for name, first, count in (("cube_shell", 60, 60), ("volume", 600, 60)):
    package = draws.build(name, draws.catalog()[name], out / "p")
    for mode in ("rate", "profile"):
        for block in range(4):
            f = out / "run.json"; f.unlink(missing_ok=True)
            r = subprocess.run([ROOT / "build/release/bin/pld-first-3d", package, f, str(first), str(count), "3840", "2160", "1", mode, "surface-stored"], env=env, capture_output=True, text=True)
            if r.returncode: print("FAILED", name, r.stderr[-400:]); break
            d = json.loads(f.read_text()); g = d.get("frame_gpu_ns"); g = st.median(g) if isinstance(g, list) else g
            rows.append(dict(scene=name, mode=mode, fps=d["count"] * 1e9 / d["elapsed_ns"] if d.get("elapsed_ns") else None, gpu_ms=g / 1e6 if g else None))
    print(name, "fps", [round(r["fps"]) for r in rows if r["scene"] == name and r["mode"] == "rate" and r["fps"]], "gpu ms", [round(r["gpu_ms"], 2) for r in rows if r["scene"] == name and r["mode"] == "profile" and r["gpu_ms"]], flush=True)
(out / "glass.json").write_text(json.dumps(rows, indent=1))
