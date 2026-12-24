#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "scipy", "cvvdp==0.5.8"]
# ///
"""A stretch of neighbouring frames beside the exact pictures of them, as a viewer meets it: at normal size and in motion. See stretch.md.

    uv run perf/c11/stretch.py take HOST COMMIT EXACT/SCENE --out DIR [--form NAME="FLAGS"] ...    # draw there, judge here
    tools/env python3 perf/c11/stretch.py draw SCENE FIRST COUNT --size WxH --out DIR [--form ...]    # in the tree that is judged, on its GPU
    uv run perf/c11/stretch.py judge EXACT/SCENE DIR    # any machine

EXACT/SCENE holds a directory for each frame as `pld-exact-frame` writes it, and values.jsonl.zst, what `pld-ir evaluate` says of
those frames. A form is what `palladion frame` is asked for beyond the exact pictures' own shutter; with none it is what a finished video has."""
import argparse
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT/"tests/reference/standard"))
from compare import oklab, read_exact, read_png, flat, write_png  # noqa: E402

SCENES = {n: f"examples/{n}/scene.py" for n in ("gearbox", "classroom", "diorama")}
DISPLAY = "standard_fhd"  # 24 inches of 1920x1080 at 0.6 m, twice the picture's height; a pixel here is a pixel there
TILE = 90
FPS = 30


# ---------------------------------------------------------------- the pictures of a tree
def draw(scene, first, count, size, out, forms):
    from palladion.ir import container
    out.mkdir(parents=True)
    subprocess.run([sys.executable, ROOT/SCENES[scene], "--build", "--out", out/"build"], check=True, cwd=ROOT, stdout=subprocess.DEVNULL)
    package, tools = out/"build/scene.pldn", ROOT/"build/release/bin"
    with (out/"values.jsonl").open("wb") as f:
        subprocess.run([tools/"pld-ir", "evaluate", package, "--frames", f"{first}:{first+count}"], check=True, stdout=f)
    record = dict(scene=scene, first=first, count=count, size=size, commit=(ROOT/".pld-sync-commit").read_text().strip() if (ROOT/".pld-sync-commit").exists() else None,
                  package=container.read(package.read_bytes()).package_hash.hex(), forms={})
    with tempfile.TemporaryDirectory(prefix="c11-stretch-", dir="/tmp") as root:
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(tools/"palladiond"))
        try:
            for name, flags in forms.items():
                (out/name).mkdir()
                said = [json.loads(subprocess.run([tools/"palladion", "frame", package, "--preset", "master-1080p", "--size", size, *flags, "--frame", str(first+k),
                                                   "--png", out/name/f"{first+k}.png", "--no-cache"], check=True, env=env, stdout=subprocess.PIPE).stdout.splitlines()[-1])
                        for k in range(count)]
                record["forms"][name] = dict(flags=flags, renderer=sorted({s["renderer"] for s in said}))
        finally:
            subprocess.run([tools/"palladion", "daemon", "stop", "--wait", "30"], env=env, stdout=subprocess.DEVNULL)
    (out/"drawn.json").write_text(json.dumps(record, indent=1) + "\n")


# ---------------------------------------------------------------- numbers
def worst_hundredth(lab):
    """Of each frame, the size of a difference in OKLab times 100 that one pixel in a hundred is over."""
    return np.quantile(np.sqrt((lab**2).sum(-1)).reshape(len(lab), -1), .99, axis=1)


def rms(d, mask, noise):
    """Over the pixels in the mask, in codes, with the exact pictures' own error taken off."""
    if not mask.any():
        return None
    return round(float(max((d[mask]**2).mean() - (noise[mask]**2).mean(), 0)**.5), 3)


def numbers(exact, error, engine):
    """`exact` and `engine` in codes of 255, `error` the standard error of each exact value: frames, lines, pixels, channels."""
    known = np.isfinite(error).all(-1)
    e = np.where(known[..., None], error, 0)
    d, level = engine-exact, np.stack([flat(f) for f in exact]) & known
    change, still = d[1:]-d[:-1], level[1:] & level[:-1]
    both = np.hypot(e[1:], e[:-1])
    lab = lambda pictures: 100*oklab(pictures)
    true, moved = lab(exact), lambda x: x[1:]-x[:-1]
    # What a perfect renderer would get: the exact value within its stated error, as the nearest of 256 codes.
    perfect = lab(np.round(exact+e*np.random.default_rng(1).standard_normal(exact.shape)))-true
    off = lab(engine)-true
    say = lambda x: dict(median=round(float(np.median(x)), 2), worst=round(float(x.max()), 2))
    return dict(
        difference=dict(oklab=say(worst_hundredth(off)), oklab_of_a_perfect_one=say(worst_hundredth(perfect)),
                        rms=rms(d, known, e), flat=rms(d, level, e), edges=rms(d, known & ~level, e), p999=round(float(np.quantile(np.abs(d[known]), .999)), 2)),
        change=dict(oklab=say(worst_hundredth(moved(off))), oklab_of_a_perfect_one=say(worst_hundredth(moved(perfect))),
                    rms=rms(change, known[1:] & known[:-1], both), flat=rms(change, still, both), edges=rms(change, known[1:] & known[:-1] & ~still, both),
                    p999=round(float(np.quantile(np.abs(change[known[1:] & known[:-1]]), .999)), 2)),
        unknown=round(float(1-known.mean()), 5))


# ---------------------------------------------------------------- what a viewer sees
def path(lab, y, x, reach=8):
    """Where what lies in the tile around (y, x) in the middle frame lies in each other, pixels down and right: from frame to frame the whole
    pixels under which the exact tile changes least, and then the rest by its slopes."""
    from scipy.ndimage import map_coordinates
    n, half = len(lab), TILE//2
    whole = [(a, b) for a in range(-reach, reach+1) for b in range(-reach, reach+1)]
    rows, cols = np.mgrid[-half:half, -half:half]

    def step(t, u, at):
        cy, cx = (int(np.clip(round(c), half, s-half)) for c, s in zip(at, lab.shape[1:3]))
        far = np.pad(lab[u], ((reach, reach), (reach, reach), (0, 0)), mode="edge")
        here = lab[t, cy-half:cy+half, cx-half:cx+half]
        moved = np.array(min(whole, key=lambda m: ((far[(top := cy-half+reach+m[0]):top+TILE, (left := cx-half+reach+m[1]):left+TILE]-here)**2).mean() + 1e-3*(m[0]**2+m[1]**2)), float)
        slopes = np.stack([np.gradient(here, axis=k)[1:-1, 1:-1].ravel() for k in (0, 1)], 1)
        for _ in range(3):
            there = np.stack([map_coordinates(lab[u, :, :, c], [rows+cy+moved[0], cols+cx+moved[1]], order=3, mode="nearest") for c in range(3)], -1)
            rest = np.linalg.lstsq(slopes, (here-there)[1:-1, 1:-1].ravel(), rcond=1e-3)[0]
            if not np.abs(rest).max() < 1:  # nothing there to hold on to
                break
            moved += rest
        return moved

    out, middle = np.zeros((n, 2)), n//2
    for t in range(middle, n-1):
        out[t+1] = out[t]+step(t, t+1, (y+out[t][0], x+out[t][1]))
    for t in range(middle, 0, -1):
        out[t-1] = out[t]+step(t, t-1, (y+out[t][0], x+out[t][1]))
    return out


def followed(pictures, y, x, moved, fine=3):
    """The tile as an eye sees it that goes along: pixels are squares, `fine` samples a side, and the tile's place is rounded to those."""
    half = TILE//2
    out = []
    for picture, (dy, dx) in zip(pictures, moved):
        rows, cols = ((np.floor((np.arange(TILE*fine)+.5+round(d*fine))/fine).astype(int)+c-half) for d, c in ((dy, y), (dx, x)))
        out.append(picture[np.clip(rows, 0, picture.shape[0]-1)][:, np.clip(cols, 0, picture.shape[1]-1)])
    return np.stack(out)


def visible(exact, engine):
    """Mantiuk and others' ColorVideoVDP, how far a video is from its original as people judged such pairs: 10 is no difference, and at 9
    three of four prefer the original. For the whole picture, and for the tile where it is lowest, with the eye at rest and with
    the eye going along with what moves there."""
    import torch
    import pycvvdp
    from pycvvdp.display_model import vvdp_display_geometry

    models, device = {}, torch.device("cuda" if torch.cuda.is_available() else "cpu")

    def score(a, b, fine=1):
        if fine not in models:
            screen = vvdp_display_geometry.load(DISPLAY)
            models[fine] = pycvvdp.cvvdp(display_name=DISPLAY, display_geometry=vvdp_display_geometry((b.shape[2], b.shape[1]), ppd=float(screen.get_ppd())*fine),
                                         device=device, quiet=True)
        tensor = lambda v: torch.tensor(np.ascontiguousarray(np.clip(v/255, 0, 1)), dtype=torch.float32, device=device)
        return round(float(models[fine].predict(tensor(a), tensor(b), dim_order="FHWC", frames_per_second=FPS)[0]), 3)

    h, w = exact.shape[1:3]
    lab = 100*oklab(exact)
    tiles = []
    for y in np.linspace(TILE//2, h-TILE//2, -(-h//TILE)).round().astype(int):
        for x in np.linspace(TILE//2, w-TILE//2, -(-w//TILE)).round().astype(int):
            place = np.s_[:, y-TILE//2:y+TILE//2, x-TILE//2:x+TILE//2]
            row = dict(at=[int(x), int(y)], rest=score(engine[place], exact[place]))
            moved = path(lab, y, x)
            row["pixels_a_frame"] = round(float(np.hypot(*(moved[-1]-moved[0]))/(len(moved)-1)), 2)
            if row["pixels_a_frame"] > .1:
                row["along"] = score(followed(engine, y, x, moved), followed(exact, y, x, moved), 3)
            tiles.append(row)
    lowest = min(tiles, key=lambda r: min(r["rest"], r.get("along", 10)))
    return dict(whole=score(engine, exact), place=min(lowest["rest"], lowest.get("along", 10)), lowest=lowest, tiles=tiles)


# ---------------------------------------------------------------- to look at
def film(exact, engine, out, scale=2, times=16):
    """Exact and engine above, their difference and its change below, sixteen times as large about grey; four times round, and once at a
    quarter of the speed."""
    d = engine-exact
    change = np.concatenate([np.zeros_like(d[:1]), d[1:]-d[:-1]])
    grey = lambda x: np.clip(128+times*x, 0, 255)
    pictures = np.concatenate([np.concatenate([exact, engine], 2), np.concatenate([grey(d), grey(change)], 2)], 1).round().clip(0, 255).astype("u1")
    order = [*range(len(pictures))]*4 + [t for t in range(len(pictures)) for _ in range(4)]
    h, w = pictures.shape[1:3]
    coder = "h264_videotoolbox" if sys.platform == "darwin" else "h264_nvenc" if Path("/dev/nvidia0").exists() else "mpeg4"
    run = subprocess.Popen(["ffmpeg", "-nostdin", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{w}x{h}", "-r", str(FPS), "-i", "-", "-vf",
                            f"scale={w*scale}:{h*scale}:flags=neighbor:out_color_matrix=bt709", "-c:v", coder, "-b:v", "60M", "-pix_fmt", "yuv420p", "-colorspace", "bt709",
                            "-color_primaries", "bt709", "-color_trc", "iec61966-2-1", "-movflags", "+faststart", out], stdin=subprocess.PIPE)
    for t in order:
        run.stdin.write(pictures[t].tobytes())
    run.stdin.close()
    if run.wait():
        raise SystemExit("ffmpeg failed")


def unlike(exact_values, drawn_values):
    """What `pld-ir evaluate` says otherwise of the two packages: the pictures can be compared only where nothing is. The names of values that differ in any frame."""
    lines = lambda p: (subprocess.run(["zstd", "-dcq", p], check=True, stdout=subprocess.PIPE).stdout if p.suffix == ".zst" else p.read_bytes()).splitlines()
    number = lambda v: float.fromhex(v) if isinstance(v, str) and re.fullmatch(r"-?(0x[0-9a-f.]+p[+-]?\d+|inf|nan)", v) else v

    def same(a, b):
        if isinstance(a, list) and isinstance(b, list):
            return len(a) == len(b) and all(map(same, a, b))
        a, b = number(a), number(b)
        return a == b or isinstance(a, float) and isinstance(b, float) and abs(a-b) <= 1e-9*max(1, abs(a), abs(b))

    def walk(a, b, name=""):
        if isinstance(a, dict) and isinstance(b, dict):
            for k in {**a, **b}:
                yield from walk(a.get(k), b.get(k), f"{name}.{k}".lstrip("."))
        elif not same(a, b):
            yield name
    out = {}
    rows = [lines(p) for p in (exact_values, drawn_values)]
    if len(rows[0]) != len(rows[1]):
        return {"frames": abs(len(rows[0])-len(rows[1]))}
    for a, b in zip(*rows):
        for name in walk(json.loads(a), json.loads(b)):
            out[name] = out.get(name, 0)+1
    return out


# ---------------------------------------------------------------- the commands
def judge(standard, drawn, partly=False):
    said = json.loads((drawn/"drawn.json").read_text())
    frames = [f for f in range(said["first"], said["first"]+said["count"]) if (standard/str(f)/"record.json").exists()]
    if len(frames) < (8 if partly else said["count"]) or frames != list(range(frames[0], frames[0]+len(frames))):
        raise SystemExit(f"{standard} has only {frames}")
    pictures, errors, records = zip(*(read_exact(standard/str(f)) for f in frames))
    exact, error, record = np.stack(pictures), np.stack(errors), records[0]
    result = dict(said, frames=len(frames), exact={k: record.get(k) for k in ("package", "renderer", "shutter", "angle", "tolerance", "light")},
                  unlike=unlike(standard/"values.jsonl.zst", drawn/"values.jsonl"), judged={})
    for name in said["forms"]:
        engine = np.stack([read_png(drawn/name/f"{f}.png")[..., :3].astype(float) for f in frames])
        if engine.shape != exact.shape:
            raise SystemExit(f"{name} is {engine.shape}, the exact pictures {exact.shape}")
        result["judged"][name] = dict(seen=visible(exact, engine), **numbers(exact, error, engine))
        film(exact, engine, drawn/f"{said['scene']}-{name}.mp4")
        write_png(drawn/f"{said['scene']}-{name}.png", engine[len(engine)//2].astype("u1"))
    (drawn/"judged.json").write_text(json.dumps(result, indent=1) + "\n")
    return result


def table(results):
    lines = ["| Stretch | Form | Seen, whole picture | Seen, worst place | Difference | Its change a frame | RMS flat, edges | Change, flat, edges |", "|---|---|---:|---:|---:|---:|---:|---:|"]
    for r in results:
        for name, j in r["judged"].items():
            d, c = j["difference"], j["change"]
            lines.append(f"| `{r['scene']}`, {r['frames']} frames | {name} | {j['seen']['whole']:.2f} | {j['seen']['place']:.2f} | {d['oklab']['worst']:.1f} | {c['oklab']['worst']:.1f} "
                         f"| {d['flat']}, {d['edges']} | {c['flat']}, {c['edges']} |")
    return "\n".join(lines)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    t, d, j = (sub.add_parser(n) for n in ("take", "draw", "judge"))
    t.add_argument("host"), t.add_argument("commit"), t.add_argument("exact", type=Path)
    d.add_argument("scene", choices=SCENES), d.add_argument("first", type=int), d.add_argument("count", type=int), d.add_argument("--size", required=True)
    j.add_argument("exact", type=Path), j.add_argument("drawn", type=Path), j.add_argument("--partly", action="store_true", help="with the first eight frames or more")
    for q in (t, d):
        q.add_argument("--out", type=Path, required=True)
        q.add_argument("--form", action="append", default=[], metavar="NAME=FLAGS")
    a = p.parse_args()
    if a.command == "draw":
        forms = {n: shlex.split(f) for n, _, f in (s.partition("=") for s in a.form)}
        return draw(a.scene, a.first, a.count, a.size, a.out, forms or {"delivered": ["--shutter-angle", "180"]})
    if a.command == "take":
        frames = sorted(int(f.name) for f in a.exact.iterdir() if f.name.isdigit())
        record = json.loads((a.exact/str(frames[0])/"record.json").read_text())
        there = f".local/share/palladion-c11-stretch/{a.commit[:12]}-{a.exact.name}"
        forms = [w for f in a.form for w in ("--form", f)]
        run = shlex.join(["python3", "perf/c11/stretch.py", "draw", a.exact.name, str(frames[0]), str(len(frames)), "--size", f"{record['width']}x{record['height']}", *forms])
        subprocess.run([ROOT/"tools/on", a.host, "--commit", a.commit, "cmake --preset release >/dev/null && cmake --build --preset release --target palladion palladiond pld-ir "
                        f"palladion_expr palladion_wire palladion_solve 2>&1 | tail -1 && rm -rf ~/{there} && {run} --out ~/{there}"], check=True, cwd=ROOT)
        a.out.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["rsync", "-a", "--exclude=build", f"{a.host}:{there}/", a.out], check=True)
        a.drawn, a.partly = a.out, True
    result = judge(a.exact, a.drawn, a.partly)
    print(table([result]))
    if result["unlike"]:
        print(f"The scene is not the exact pictures' own: {result['unlike']}")
    return bool(result["unlike"])


if __name__ == "__main__":
    sys.exit(main())
