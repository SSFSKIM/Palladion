#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "scipy", "cvvdp==0.5.8"]
# ///
"""A stretch of neighbouring frames beside the exact pictures of them, as a viewer meets it: at normal size and in motion. See stretch.md.

    tools/env python3 perf/c11/stretch.py draw TREE SCENE FIRST COUNT --size WxH --out DIR [--form ...]    # with TREE's release build, on its GPU
    uv run perf/c11/stretch.py judge EXACT/SCENE DIR    # any machine, two minutes for 480 by 270; 1080p wants a GPU
    tools/env python3 perf/c11/stretch.py file TREE PACKAGE MOVIE FIRST COUNT --out DIR    # a finished file beside the pictures it was made from: drawn/, halved/, file/
    uv run perf/c11/stretch.py compare ORIGINAL OTHER --out DIR    # two folders of pictures and no scene: NUMBER.png, or NUMBER/ as pld-exact-frame writes it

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

HERE = Path(__file__).resolve()
sys.path.insert(0, str(HERE.parents[2]/"tests/reference/standard"))
from compare import flat, oklab, read_exact, read_png, write_png

SCENES = {n: f"examples/{n}/scene.py" for n in ("gearbox", "classroom", "diorama")}
DISPLAY = "standard_fhd"  # 24 inches of 1920x1080 at 0.6 m, twice the picture's height; a pixel here is a pixel there
TILE = 90
ALONG = 24  # tiles where the eye goes along too: of a large picture those that look worst to the eye at rest


# ---------------------------------------------------------------- the pictures of a tree
def sent_on(tree):
    """The share of what shuts a sky out that is sent on, by which this tree lights a scene: 0 before the definition had one."""
    said = re.search(r"kSkySentOn = ([0-9.]+)", light.read_text()) if (light := tree/"cpp/eval/src/frame_light.h").exists() else None
    return float(said[1]) if said else 0.


def as_a_video(tree):
    """What makes `palladion frame` draw a frame as a video has it. From the 52nd landing on the edges of solids can be cleaned, and whether a still
    has that without a word may change: one that did would be scored for a picture that no video shows. A form that says `--edges` itself comes later and is heeded."""
    jobs = tree/"cpp/daemon/jobs/schema/jobs.fbs"
    return ("--edges", "samples") if jobs.exists() and re.search(r"^\s*edges: string;", jobs.read_text(), re.M) else ()


def draw(tree, scene, first, count, size, out, forms):
    from palladion.ir import container, schema_fb as fb
    out.mkdir(parents=True)
    subprocess.run([sys.executable, tree/SCENES[scene], "--build", "--out", out/"build"], check=True, cwd=tree, stdout=subprocess.DEVNULL)
    package, tools = out/"build/scene.pldn", tree/"build/release/bin"
    with (out/"values.jsonl").open("wb") as f:
        subprocess.run([tree/"build/release/cpp/ir/pld-ir", "evaluate", package, "--frames", f"{first}:{first+count}"], check=True, stdout=f)
    whole = container.read(package.read_bytes())
    rate = fb.ScenePackage.GetRootAs(whole.ir, 0).FrameRate()
    record = dict(scene=scene, first=first, count=count, fps=rate.Num()/rate.Den(), size=size, commit=(tree/".pld-sync-commit").read_text().strip() if (tree/".pld-sync-commit").exists() else None,
                  package=whole.package_hash.hex(), sky_sent_on=sent_on(tree), edges=as_a_video(tree)[1:], forms={})
    with tempfile.TemporaryDirectory(prefix="c11-stretch-", dir="/tmp", ignore_cleanup_errors=True) as root:
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(tools/"palladiond"))
        try:
            for name, flags in forms.items():
                (out/name).mkdir()
                said = [json.loads(subprocess.run([tools/"palladion", "frame", package, "--preset", "master-1080p", "--size", size, *as_a_video(tree), *flags, "--frame", str(first+k),
                                                   "--png", out/name/f"{first+k}.png", "--no-cache"], check=True, env=env, stdout=subprocess.PIPE).stdout.splitlines()[-1])
                        for k in range(count)]
                record["forms"][name] = dict(flags=flags, renderer=sorted({s["renderer"] for s in said}))
        finally:
            subprocess.run([tools/"palladion", "daemon", "stop", "--wait", "30"], env=env, stdout=subprocess.DEVNULL)
    (out/"drawn.json").write_text(json.dumps(record, indent=1) + "\n")


def file(tree, package, movie, first, count, out, own=None, screen=None, spread="bilinear"):
    """Three folders of pictures for `compare`: drawn/ as `palladion frame` gives them with a video's edges, which is what a finished video is made from; file/ as a player shows
    the finished file on a screen of 8 bits; and halved/, the drawn ones with their colour at half the size and back and no other loss.
    `own` is the package's frame that the movie's `first` shows, where the movie is a film of several. With `screen`, WxH, all three are what a
    screen of that size shows of a larger movie. `spread` is bilinear or bicubic, how the player spreads the colour."""
    out.mkdir(parents=True)
    for name in ("drawn", "halved", "file"):
        (out/name).mkdir()
    tools = tree/"build/release/bin"
    said = json.loads(subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height,r_frame_rate,chroma_location", "-of", "json", movie], check=True, stdout=subprocess.PIPE).stdout)["streams"][0]
    size = f"{said['width']}x{said['height']}"
    with tempfile.TemporaryDirectory(prefix="c11-stretch-", dir="/tmp", ignore_cleanup_errors=True) as root:
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(tools/"palladiond"))
        try:
            for k in range(first, first+count):
                draw = [tools/"palladion", "frame", package, "--preset", "master-1080p", "--size", size, *as_a_video(tree), "--frame", str(k if own is None else k-first+own), "--png", out/"drawn"/f"{k}.png", "--no-cache"]
                run = lambda *flags: json.loads(subprocess.run([*draw, *flags], check=True, env=env, stdout=subprocess.PIPE).stdout.splitlines()[-1])
                if run()["tier1"]:  # a finished video blurs the frames that have 3D in them, and no others
                    run("--shutter-angle", "180")
        finally:
            subprocess.run([tools/"palladion", "daemon", "stop", "--wait", "30"], env=env, stdout=subprocess.DEVNULL)
    # A player's work: half-size colour spread bilinearly from where the file says its samples lie (swscale by itself takes them to lie in the middle), as browsers and the systems' players do.
    across, down = dict(topleft=(0, 0), center=(128, 128)).get(said.get("chroma_location"), (0, 128))
    fitted = f"scale={screen.replace('x', ':')}:flags=bicubic+accurate_rnd" if screen else "null"
    shown = (f"scale=in_h_chr_pos={across}:in_v_chr_pos={down}:flags={spread}+accurate_rnd,format=yuv444p10le,"
             f"scale=in_color_matrix=bt709:in_range=tv:flags=accurate_rnd+full_chroma_int,format=gbrp10le,{fitted},format=rgb24")
    pictures = lambda name: ("-fps_mode", "passthrough", "-pred", "up", "-start_number", str(first), out/name/"%d.png")  # a filter that read_png undoes a line at a time
    run = lambda *command: subprocess.run(["ffmpeg", "-nostdin", "-v", "error", *command], check=True)
    run("-i", movie, "-vf", f"select=between(n\\,{first}\\,{first+count-1}),{shown}", *pictures("file"))
    run("-start_number", str(first), "-i", out/"drawn/%d.png", "-vf",
        f"scale=out_color_matrix=bt709:out_range=tv:out_h_chr_pos={across}:out_v_chr_pos={down}:flags=bicubic+accurate_rnd+full_chroma_inp,format=yuv420p10le,{shown}", *pictures("halved"))
    if screen:
        (out/"drawn").rename(out/"whole")
        (out/"drawn").mkdir()
        run("-start_number", str(first), "-i", out/"whole/%d.png", "-vf", f"format=gbrp10le,{fitted},format=rgb24", *pictures("drawn"))
    (out/"file.json").write_text(json.dumps(dict(package=str(package), movie=str(movie), first=first, count=count, size=size, rate=said["r_frame_rate"], colour_at=said.get("chroma_location"), spread=spread, screen=screen), indent=1) + "\n")


# ---------------------------------------------------------------- numbers
def worst_hundredth(lab):
    """Of each frame, the size of a difference in OKLab times 100 that one pixel in a hundred is over."""
    return np.quantile(np.sqrt((lab**2).sum(-1)).reshape(len(lab), -1), .99, axis=1)


def rms(d, mask, noise):
    """Over the pixels in the mask, in codes, with the exact pictures' own error taken off."""
    if not mask.any():
        return None
    return round(float(max((d[mask]**2).mean() - (noise[mask]**2).mean(), 0)**.5), 3)


def tiles(h, w):
    """Middles of the tiles that cover a picture, down and right."""
    return [(int(y), int(x)) for y in np.linspace(TILE//2, h-TILE//2, -(-h//TILE)).round() for x in np.linspace(TILE//2, w-TILE//2, -(-w//TILE)).round()]


def around(y, x):
    return np.s_[..., y-TILE//2:y+TILE//2, x-TILE//2:x+TILE//2, :]


def step(off):
    """The largest change of a whole tile's mean from one frame to the next: what a view that is swapped or a class that changes leaves."""
    at = tiles(*off.shape[1:3])
    means = np.stack([off[around(*c)].mean((1, 2)) for c in at], 1)
    size = np.sqrt(((means[1:]-means[:-1])**2).sum(-1))
    t, k = np.unravel_index(size.argmax(), size.shape)
    return dict(oklab=round(float(size[t, k]), 3), to_frame=int(t)+1, at=[at[k][1], at[k][0]])


def edges(exact):
    return ~np.stack([flat(f) for f in exact])


def a_perfect_one(exact, error):
    """What a perfect renderer would give: the exact value within its stated error, as the nearest of 256 codes."""
    return np.round(exact+np.where(np.isfinite(error), error, 0)*np.random.default_rng(1).standard_normal(exact.shape))


def numbers(exact, error, engine):
    """`exact` and `engine` in codes of 255, `error` the standard error of each exact value: frames, lines, pixels, channels."""
    known = np.isfinite(error).all(-1)
    e = np.where(known[..., None], error, 0)
    d, level = engine-exact, np.stack([flat(f) for f in exact]) & known
    change, still = d[1:]-d[:-1], level[1:] & level[:-1]
    both = np.hypot(e[1:], e[:-1])
    lab = lambda pictures: 100*oklab(pictures)
    true, moved = lab(exact), lambda x: x[1:]-x[:-1]
    perfect = lab(a_perfect_one(exact, e))-true
    off = lab(engine)-true
    say = lambda x: dict(median=round(float(np.median(x)), 2), worst=round(float(x.max()), 2))
    return dict(
        difference=dict(oklab=say(worst_hundredth(off)), oklab_of_a_perfect_one=say(worst_hundredth(perfect)),
                        rms=rms(d, known, e), flat=rms(d, level, e), edges=rms(d, known & ~level, e), p999=round(float(np.quantile(np.abs(d[known]), .999)), 2)),
        change=None if len(exact) < 2 else dict(oklab=say(worst_hundredth(moved(off))), oklab_of_a_perfect_one=say(worst_hundredth(moved(perfect))),
                    rms=rms(change, known[1:] & known[:-1], both), flat=rms(change, still, both), edges=rms(change, known[1:] & known[:-1] & ~still, both),
                    p999=round(float(np.quantile(np.abs(change[known[1:] & known[:-1]]), .999)), 2)),
        step=step(off) if len(exact) > 1 else None, unknown=round(float(1-known.mean()), 5))


# ---------------------------------------------------------------- what a viewer sees
def path(lab, y, x, reach=8):
    """Where what lies in the tile around (y, x) in the middle frame lies in each other, pixels down and right: from frame to frame the whole
    pixels under which the exact tile changes least, and then the rest by its slopes."""
    from scipy.ndimage import map_coordinates
    n, half, rim = len(lab), TILE//2, reach+8  # so far out a spline's ends don't matter
    whole = [(a, b) for a in range(-reach, reach+1) for b in range(-reach, reach+1)]
    rows, cols = np.mgrid[rim:rim+TILE, rim:rim+TILE]

    def step(t, u, at):
        cy, cx = (int(np.clip(round(c), half, s-half)) for c, s in zip(at, lab.shape[1:3]))
        far = lab[u][np.ix_(*(np.arange(c-half-rim, c+half+rim).clip(0, s-1) for c, s in zip((cy, cx), lab.shape[1:3])))]
        here = lab[t, cy-half:cy+half, cx-half:cx+half]
        moved = np.array(min(whole, key=lambda m: ((far[rim+m[0]:rim+m[0]+TILE, rim+m[1]:rim+m[1]+TILE]-here)**2).mean() + 1e-3*(m[0]**2+m[1]**2)), float)
        slopes = np.stack([np.gradient(here, axis=k)[1:-1, 1:-1].ravel() for k in (0, 1)], 1)
        for _ in range(3):
            there = np.stack([map_coordinates(far[..., c], [rows+moved[0], cols+moved[1]], order=3, mode="nearest") for c in range(3)], -1)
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


def viewer(fps, dark=False):
    """score(video, original, fine=1), codes of 255, by ColorVideoVDP; `fine` samples a side of a pixel, and one frame is a still. The screen has
    200 cd/m2 and a contrast of 1000, in an office of 250 lux, which lifts its black, or in a dark room."""
    import torch
    import pycvvdp
    from pycvvdp.display_model import vvdp_display_geometry, vvdp_display_photo_eotf

    models, device = {}, torch.device("cuda" if torch.cuda.is_available() else "cpu")

    def score(a, b, fine=1):
        if fine not in models:
            screen = vvdp_display_geometry.load(DISPLAY)
            models[fine] = pycvvdp.cvvdp(display_name=DISPLAY, display_photometry=vvdp_display_photo_eotf(200, contrast=1000, E_ambient=0 if dark else 250), display_geometry=vvdp_display_geometry((b.shape[2], b.shape[1]), ppd=float(screen.get_ppd())*fine),
                                         device=device, quiet=True)
        tensor = lambda v: torch.tensor(np.ascontiguousarray(np.clip(v/255, 0, 1)), dtype=torch.float32, device=device)
        return round(float(models[fine].predict(tensor(a), tensor(b), dim_order="FHWC", frames_per_second=fps if len(a) > 1 else 0)[0]), 3)
    return score


def visible(exact, engine, fps, dark=False):
    """Mantiuk and others' ColorVideoVDP, how far a video is from its original as people judged such pairs: 10 is no difference, and at 9
    three of four prefer the original. For the whole picture, and for the tile where it is lowest, with the eye at rest and with
    the eye going along with what moves there; and of the paused frames the same of the lowest."""
    score = viewer(fps, dark)
    h, w = exact.shape[1:3]
    lab = 100*oklab(exact)
    rows = []
    for row in sorted((dict(at=[x, y], rest=score(engine[around(y, x)], exact[around(y, x)])) for y, x in tiles(h, w)), key=lambda r: r["rest"]):
        rows.append(row)
        if len(rows) > ALONG:
            continue
        x, y = row["at"]
        moved = path(lab, y, x)
        row["pixels_a_frame"] = round(float(np.hypot(*(moved[-1]-moved[0]))/max(len(moved)-1, 1)), 2)
        if row["pixels_a_frame"] > .1:
            row["along"] = score(followed(engine, y, x, moved), followed(exact, y, x, moved), 3)
    lowest = min(rows, key=lambda r: min(r["rest"], r.get("along", 10)))
    stills = [score(engine[t:t+1], exact[t:t+1]) for t in range(len(exact))]
    t = int(np.argmin(stills))
    at = min(((score(engine[t:t+1][around(y, x)], exact[t:t+1][around(y, x)]), [x, y]) for y, x in tiles(h, w)))
    return dict(whole=score(engine, exact), place=min(lowest["rest"], lowest.get("along", 10)), lowest=lowest, tiles=rows,
                paused=dict(whole=stills[t], place=at[0], frame=t, at=at[1]))


def least(exact, engine, fps, dark=False):
    """The whole picture, and the place that is lowest to the eye at rest."""
    score = viewer(fps, dark)
    place, at = min((score(engine[around(y, x)], exact[around(y, x)]), [x, y]) for y, x in tiles(*exact.shape[1:3]))
    return dict(whole=score(engine, exact), place=place, at=at)


def parts(exact, engine, fps):
    """What the edges cost: the exact pictures with the engine's pixels where a pixel or a neighbour of it is an edge in them, and with the engine's others.
    And what flickers or crawls: the exact pictures with the engine's error but for what a pixel has of it all along, whole and in the place where that is lowest."""
    score, edge = viewer(fps), edges(exact)[..., None]
    out = dict(share=round(float(edge.mean()), 3), edges=score(np.where(edge, engine, exact), exact), others=score(np.where(edge, exact, engine), exact))
    if len(exact) > 1:
        out["changing"] = least(exact, exact + (engine-exact) - np.median(engine-exact, 0), fps)
    return out


# ---------------------------------------------------------------- to look at
def film(exact, engine, fps, out, times=16):
    """Exact and engine above, their difference and its change below, sixteen times as large about grey; four times round, and once at a
    quarter of the speed."""
    d = engine-exact
    change = np.concatenate([np.zeros_like(d[:1]), d[1:]-d[:-1]])
    grey = lambda x: np.clip(128+times*x, 0, 255)
    pictures = np.concatenate([np.concatenate([exact, engine], 2), np.concatenate([grey(d), grey(change)], 2)], 1).round().clip(0, 255).astype("u1")
    order = [*range(len(pictures))]*4 + [t for t in range(len(pictures)) for _ in range(4)]
    h, w = pictures.shape[1:3]
    scale = 2 if w < 1920 else 1
    coder = "h264_videotoolbox" if sys.platform == "darwin" else "h264_nvenc" if Path("/dev/nvidia0").exists() else "mpeg4"
    run = subprocess.Popen(["ffmpeg", "-nostdin", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{w}x{h}", "-r", str(fps), "-i", "-", "-vf",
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
def verdict(exact, error, engine, fps, film_to):
    film(exact, engine, fps, film_to.with_suffix(".mp4"))
    write_png(film_to.with_suffix(".png"), engine[len(engine)//2].round().clip(0, 255).astype("u1"))
    perfect = a_perfect_one(exact, error)
    return dict(seen=visible(exact, engine, fps), dark_room=visible(exact, engine, fps, dark=True), parts=parts(exact, engine, fps),
                perfect=least(exact, perfect, fps), perfect_in_a_dark_room=least(exact, perfect, fps, dark=True), **numbers(exact, error, engine))


def judge(standard, drawn, partly=False):
    said = json.loads((drawn/"drawn.json").read_text())
    frames = [f for f in range(said["first"], said["first"]+said["count"]) if (standard/str(f)/"record.json").exists()]
    if len(frames) < (8 if partly else said["count"]) or frames != list(range(frames[0], frames[0]+len(frames))):
        raise SystemExit(f"{standard} has only {frames}")
    pictures, errors, records = zip(*(read_exact(standard/str(f)) for f in frames))
    exact, error, record = np.stack(pictures), np.stack(errors), records[0]
    if (theirs := record.get("sky_sent_on", 0)) != (ours := said.get("sky_sent_on", 0)):
        raise SystemExit(f"lit by two definitions: of the light that something shuts out the exact pictures send {theirs} on, the tree's {ours}")
    result = dict(said, frames=len(frames), exact={k: record.get(k) for k in ("package", "renderer", "shutter", "angle", "tolerance", "light")},
                  unlike=unlike(standard/"values.jsonl.zst", drawn/"values.jsonl"), judged={})
    for name in said["forms"]:
        engine = np.stack([read_png(drawn/name/f"{f}.png")[..., :3].astype(float) for f in frames])
        if engine.shape != exact.shape:
            raise SystemExit(f"{name} is {engine.shape}, the exact pictures {exact.shape}")
        result["judged"][name] = verdict(exact, error, engine, said["fps"], drawn/f"{said['scene']}-{name}")
    (drawn/"judged.json").write_text(json.dumps(result, indent=1) + "\n")
    return result


def folder(directory):
    """{frame: (codes of 255, the stated error)} of the pictures in a directory: NUMBER.png, or NUMBER/ as `pld-exact-frame` writes it."""
    out = {}
    for p in directory.iterdir():
        if p.suffix == ".png" and p.stem.isdigit():
            picture = read_png(p)[..., :3].astype(float)
            out[int(p.stem)] = picture, np.zeros(picture.shape)
        elif p.name.isdigit() and (p/"record.json").exists():
            out[int(p.name)] = read_exact(p)[:2]
    return out


def compare(original, other, fps, out):
    """Two folders of pictures and nothing else: the frames that both have."""
    a, b = folder(original), folder(other)
    frames = sorted(a.keys() & b.keys())
    if not frames or frames != list(range(frames[0], frames[0]+len(frames))) or len({p.shape for f in frames for p in (a[f][0], b[f][0])}) > 1:
        raise SystemExit(f"no stretch of one size in both: {frames}")
    out.mkdir(parents=True, exist_ok=True)
    result = dict(scene=original.name, first=frames[0], frames=len(frames), fps=fps, unlike={},
                  judged={other.name: verdict(np.stack([a[f][0] for f in frames]), np.stack([a[f][1] for f in frames]), np.stack([b[f][0] for f in frames]), fps, out/other.name)})
    (out/"judged.json").write_text(json.dumps(result, indent=1) + "\n")
    return result


def table(results):
    lines = ["| Stretch | Form | **Seen: whole, worst place** | in a dark room | a perfect picture of 8 bits: in the office, in the dark | paused | its edges alone, the rest alone | what changes alone | Largest step of a tile | Difference | Its change | RMS flat, edges | Change flat, edges |",
             "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    pair = lambda x: f"{x['whole']:.2f}, {x['place']:.2f}"
    for r in results:
        for name, j in r["judged"].items():
            d, c, p, s = j["difference"], j["change"], j["parts"], j["step"]
            cells = [f"`{r['scene']}`, {r['frames']} from {r['first']}", name, f"**{pair(j['seen'])}**", pair(j["dark_room"]), f"{j['perfect']['place']:.2f}, {j['perfect_in_a_dark_room']['place']:.2f}", pair(j["seen"]["paused"]), f"{p['edges']:.2f}, {p['others']:.2f}", pair(p["changing"]) if "changing" in p else "–",
                     f"{s['oklab']:.2f} at {r['first']+s['to_frame']}, {tuple(s['at'])}" if s else "–", f"{d['oklab']['worst']:.1f}", f"{c['oklab']['worst']:.1f}" if c else "–",
                     f"{d['flat']}, {d['edges']}", f"{c['flat']}, {c['edges']}" if c else "–"]
            lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    d, j, c, f = (sub.add_parser(n) for n in ("draw", "judge", "compare", "file"))
    f.add_argument("--spread", choices=("bilinear", "bicubic"), default="bilinear", help="how the player spreads the colour"), f.add_argument("--screen", metavar="WxH", help="what a screen of this size shows of a larger movie"), f.add_argument("tree", type=Path), f.add_argument("package", type=Path), f.add_argument("movie", type=Path), f.add_argument("first", type=int), f.add_argument("count", type=int), f.add_argument("--out", type=Path, required=True)
    c.add_argument("original", type=Path), c.add_argument("other", type=Path), c.add_argument("--fps", type=float, default=60), c.add_argument("--out", type=Path, required=True)
    d.add_argument("tree", type=Path), d.add_argument("scene", choices=SCENES), d.add_argument("first", type=int), d.add_argument("count", type=int), d.add_argument("--size", required=True)
    j.add_argument("exact", type=Path), j.add_argument("drawn", type=Path), j.add_argument("--partly", action="store_true", help="with the first eight frames or more")
    d.add_argument("--out", type=Path, required=True), d.add_argument("--form", action="append", default=[], metavar="NAME=FLAGS")
    a = p.parse_args()
    if a.command == "draw":
        forms = {n: shlex.split(f) for n, _, f in (s.partition("=") for s in a.form)}
        return draw(a.tree.resolve(), a.scene, a.first, a.count, a.size, a.out.resolve(), forms or {"delivered": ["--shutter-angle", "180"]})
    if a.command == "file":
        return file(a.tree.resolve(), a.package.resolve(), a.movie.resolve(), a.first, a.count, a.out.resolve(), screen=a.screen, spread=a.spread)
    result = compare(a.original, a.other, a.fps, a.out) if a.command == "compare" else judge(a.exact, a.drawn, a.partly)
    print(table([result]))
    if result["unlike"]:
        print(f"The scene is not the exact pictures' own: {result['unlike']}")
    return bool(result["unlike"])


if __name__ == "__main__":
    sys.exit(main())
