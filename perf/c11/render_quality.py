"""2D raster accuracy against the exact-area reference, before video conversion. Not speed."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

import numpy as np

if __package__:
    from . import suite
else:
    import suite

BIN = suite.revision.BIN
TOOLS = suite.TOOLS + [BIN/n for n in ("pld-overlay-pdl", "pld-tier0", "pld-exact", "pld-compare")]
HEIGHTS = (180, 360, 720, 1080, 2160)
MODES = ("hybrid64", "mask64", "analytic")


def _sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def _preview(path, dest, w, h):
    rgba = np.memmap(path, dtype="<f4", mode="r", shape=(h, w, 4))
    # K4 promotes float samples before rounding. Bound temporary storage at 4K.
    rgb = np.empty((h, w, 3), dtype=np.uint8)
    for y in range(0, h, 128):
        block = rgba[y:y+128, :, :3].astype(np.float64)
        rgb[y:y+128] = np.floor(np.clip(block, 0, 1)*255+.5)
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
                    "-s", f"{w}x{h}", "-i", "-", "-frames:v", "1", "-threads", "1", dest],
                   input=rgb.tobytes(), check=True)


def _position(package, position, dest, work, w, h):
    size = f"{w}x{h}"
    pdl = work/"overlay.pdl"
    subprocess.run([BIN/"pld-overlay-pdl", package, "--frame", str(position), "--size", size,
                    "--out", pdl], check=True)
    subprocess.run([BIN/"pld-exact", pdl, "--out", work/"reference", "--frames", "0", "--threads", "1"],
                   check=True, stdout=subprocess.DEVNULL)
    reference, = work.glob("reference_f*_s*.f32")
    png = dest/f"{position}-exact.png"
    shutil.copyfile(reference.with_suffix(".png"), png)
    modes = {}
    for mode in MODES:
        subprocess.run([BIN/"pld-tier0", "render", pdl, "--mode", mode, "--out", work/mode,
                        "--frames", "0", "--threads", "1"], check=True, stdout=subprocess.DEVNULL)
        candidate, = work.glob(f"{mode}_f*_s*.f32")
        heat = dest/f"{position}-{mode}-error.png"
        preview = dest/f"{position}-{mode}.png"
        comparison = json.loads(subprocess.check_output(
            [BIN/"pld-compare", "image", reference, candidate, "--size", size, "--heatmap", heat]))
        if comparison["size"] != [w, h] or comparison["channels"] != 4:
            raise ValueError("unexpected comparison grid")
        _preview(candidate, preview, w, h)
        modes[mode] = {k: comparison[k] for k in
                       ("psnr_db", "max_abs_code", "worst_pixel", "pixels_over", "delta_e2000")}
        modes[mode].update(preview=preview.name, heatmap=heat.name, candidate_sha256=_sha(candidate))
        candidate.unlink()
    return dict(position=position, pdl_sha256=_sha(pdl), reference=png.name,
                reference_sha256=_sha(reference), modes=modes)


def measure(name, positions, height, dest):
    catalog = suite.catalog([name])
    if catalog["gaps"]:
        raise ValueError(catalog["gaps"][name])
    shot, = catalog["shots"]
    if shot["family"] not in ("illustration", "math"):
        raise ValueError("this oracle covers 2D shots only")
    if not positions or sorted(set(positions)) != positions or not 0 <= positions[0] <= positions[-1] < shot["frames"]:
        raise ValueError("expected ordered distinct positions in the shot")
    if height not in HEIGHTS:
        raise ValueError("unsupported height")
    width = height*16//9
    dest.mkdir()
    with suite.private_build(shot) as (root, script, env):
        original, _ = suite._build(shot, script, root/"first", env)
        if original["nodes"].get("Surface") or original["nodes"].get("Light"):
            raise ValueError("2D comparison cannot measure a backdrop")
        result = dict(provenance="CPU 2D raster vs exact area; no speed, delivery or visual preference",
                      shot=name, input_sha256=shot["input_sha256"], package_hash=original["package_hash"],
                      extent=[width, height], steps=1, tools={p.name: _sha(p) for p in TOOLS}, frames=[])
        for i in positions:
            with tempfile.TemporaryDirectory(dir=root) as scratch:
                result["frames"].append(_position(root/"first/scene.pldn", i, dest, Path(scratch), width, height))
    (dest/"report.json").write_text(json.dumps(result, indent=2, allow_nan=False)+"\n")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("shot", choices=suite.SHOTS)
    parser.add_argument("positions", type=int, nargs="+")
    parser.add_argument("--height", type=int, choices=HEIGHTS, default=1080)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    measure(args.shot, args.positions, args.height, args.out)
    print(args.out/"report.json")
