"""Are the new renderer's 2D pictures as accurate as the old one's, on shots nobody tuned? No speed. See renderer-quality.md."""
import argparse
from concurrent.futures import ProcessPoolExecutor
import gzip
import hashlib
from itertools import repeat
import json
from math import log10, sqrt
import os
from pathlib import Path
import re
import shutil
from statistics import mean, median
import subprocess
import tempfile

from . import renderer_transfer, suite
from .evidence import require

RECORD = Path(__file__).with_name("renderer-quality.json.gz")
SOLIDS = Path(__file__).with_name("renderer-solids.json")
HEIGHTS = (1080, 2160)
PER_SHOT = 6
PASSES = dict(tier0="the old one", coverage2d="the new one")
OVER = 8  # codes of 255: where a pixel's error can be seen on a flat ground


def moments(name, frames):
    """The first of two neighbouring frames in each sixth of a shot, drawn by a hash and so blind to what they show."""
    last = frames-1
    require(last >= PER_SHOT, "too short")
    return [min(range(k*last//PER_SHOT, (k+1)*last//PER_SHOT),
                key=lambda i: hashlib.sha256(f"c11-renderer-quality-v1/{name}/{i}".encode()).digest()) for k in range(PER_SHOT)]


def shots():
    """The library's 2D shots, without the held-out ones."""
    return [n for n, s in suite.SHOTS.items() if s[0] in ("math", "illustration") and renderer_transfer.group(n) != "held out"]


def planes(rgb, w, h):
    """BT.709 limited-range Y, Cb and Cr of 8-bit sRGB values, unrounded, the chroma averaged over 2x2 pixels."""
    import numpy as np

    y = rgb@np.array([.2126, .7152, .0722], "f4")
    chroma = (((rgb[:, c]-y)/d).reshape(h//2, 2, w//2, 2).mean((1, 3)).ravel()*224/255+128 for c, d in ((2, 1.8556), (0, 1.5748)))
    return np.concatenate([y*219/255+16, *chroma])


def decoded(movie, first, fps, w, h, count=2, bits=8):
    """The planes of neighbouring frames as the file of so many bits holds them, in codes of 8. ffmpeg takes the frame nearest
    to the time asked for, so half a frame early is either of two."""
    import numpy as np

    raw = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-ss", f"{max(first-.1, 0)/fps:.6f}", "-i", movie, "-frames:v", str(count),
                          "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", {8: "yuv420p", 10: "yuv420p10le"}[bits], "-"],
                         check=True, stdout=subprocess.PIPE).stdout
    codes = np.frombuffer(raw, "<u2" if bits > 8 else "u1")
    require(len(codes) == count*w*h*3//2, f"{movie.name}: not {count} pictures from frame {first}")
    return codes.reshape(count, -1)/np.float32(1 << bits-8)


def exactly(package, frame, w, h, tmp, env):
    """The frame's exact area, in codes of 255."""
    import numpy as np

    subprocess.run([suite.BIN/"pld-overlay-pdl", package, "--frame", str(frame), "--size", f"{w}x{h}",
                    "--stroke-tolerance", "0.001", "--out", tmp/f"{frame}.pdl"], check=True, env=env)
    subprocess.run([suite.BIN/"pld-exact", tmp/f"{frame}.pdl", "--out", tmp/f"{frame}", "--threads", "2"],
                   check=True, stdout=subprocess.DEVNULL, env=env)
    return np.fromfile(tmp/f"{frame}_f0_s1.f32", "<f4").reshape(-1, 4)[:, :3]*255


def error(package, first, h, tmp, env, movies):
    """Each pass against the exact area of the same frame, and how its error changes from that frame to the next; and
    finished files against it, {pass or other name: its two pictures}."""
    import numpy as np

    w = h*16//9
    pair = [first, first+1]
    subprocess.run([suite.BIN/"pld-both-passes", package, str(w), str(h), tmp, *map(str, pair)], check=True, env=env)
    exact = [exactly(package, i, w, h, tmp, env) for i in pair]
    out = {}
    for name in PASSES:
        off = [np.fromfile(tmp/f"{i}-{name}.rgb", "u1").reshape(-1, 3).astype("f4")-e for i, e in zip(pair, exact)]
        worst, moved = (np.abs(d).max(1) for d in (off[0], off[1]-off[0]))
        seen = json.loads(subprocess.check_output([suite.BIN/"pld-compare", "image", tmp/f"{first}_f0_s1.f32",
                                                   tmp/f"{first}-{name}.rgb", "--size", f"{w}x{h}"], env=env))
        out[name] = dict(mse=float((off[0].astype("f8")**2).mean()), worst=float(worst.max()), over=int((worst > OVER).sum()),
                         at=int(worst.argmax()), step_mse=float(((off[1]-off[0]).astype("f8")**2).mean()),
                         step_worst=float(moved.max()), step_over=int((moved > OVER).sum()), delta_e=seen["delta_e2000"]["max"])
    for name, movie in (movies or {}).items():
        off = [picture-planes(e, w, h) for picture, e in zip(movie, exact)]
        out.setdefault(name, {})["file"] = [float((d.astype("f8")**2).mean()) for d in (off[0][:w*h], off[0][w*h:], (off[1]-off[0])[:w*h])]
    return out


def package(name, out):
    catalog = suite.catalog([name])
    require(not catalog["gaps"], str(catalog["gaps"]))
    shot, = catalog["shots"]
    with suite.private_build(shot) as (root, script, env):
        suite._build(shot, script, root/"first", env)
        shutil.copyfile(root/"first/scene.pldn", out/f"{name}.pldn")


def solids():
    """Its shots with 3D in them."""
    return [n for n in suite.SHOTS if renderer_transfer.group(n) == "3D and mixed"]


def films(directory, names, *flags, suffix="mp4"):
    """Each package as a finished file from each renderer, untimed, on a booked device."""
    from . import executor

    for name in PASSES:
        with tempfile.TemporaryDirectory(prefix="c11-quality-", dir="/tmp") as root:
            env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(suite.BIN/"palladiond"),
                       PALLADION_DAEMON_IDLE_EXIT="60", PALLADION_FRAME_PATH="present" if name == "tier0" else "loop", PALLADION_2D="")
            try:
                for shot in names:
                    for h, preset in zip(HEIGHTS, ("master-1080p", "master-4k"), strict=True):
                        subprocess.run([suite.BIN/"palladion", "master", directory/f"{shot}.pldn", "--preset", preset, "--no-cache", *flags,
                                        "--out", directory/f"{shot}-{h}-{name}.{suffix}"], check=True, env=env)
            finally:
                executor.stop_private(suite.BIN/"palladion", env)


def measure(task, directory, files):
    """`directory` holds NAME.pldn and, with `files`, NAME-HEIGHT-PASS.mp4 made from it."""
    name, h, first = task
    movies = {p: decoded(directory/f"{name}-{h}-{p}.mp4", first, suite.SHOTS[name][4], h*16//9, h) for p in PASSES} if files else None
    with tempfile.TemporaryDirectory(prefix="c11-quality-") as tmp:
        try:
            return dict(frame=first, height=h, passes=error(directory/f"{name}.pldn", first, h, Path(tmp), dict(os.environ), movies))
        except subprocess.CalledProcessError as e:
            return dict(frame=first, height=h, refused=Path(e.cmd[0]).name)


def hold(name, directory, h=1080):
    """The luma error of each renderer's file over the first 40 frames of the shot's longest hold, or None without one."""
    keys = [json.loads(line)["frame_key"] for line in
            subprocess.check_output([suite.IR, "keys", directory/f"{name}.pldn", "--steps", "1"]).splitlines()]
    starts = [i for i in range(len(keys)) if not i or keys[i] != keys[i-1]]
    length, first = max((b-a, a) for a, b in zip(starts, [*starts[1:], len(keys)]))
    if length < 40:
        return None
    w = h*16//9
    with tempfile.TemporaryDirectory(prefix="c11-quality-") as tmp:
        exact = planes(exactly(directory/f"{name}.pldn", first, w, h, Path(tmp), dict(os.environ)), w, h)[:w*h]
    return dict(first=first, frames=length, luma={
        p: [round(float(((picture[:w*h]-exact).astype("f8")**2).mean()), 6) for picture in
            decoded(directory/f"{name}-{h}-{p}.mp4", first, suite.SHOTS[name][4], w, h, 40)] for p in PASSES})


def alike(task, directory):
    """Both renderers' own pictures of a shot that has no exact one, every frame, from lossless files; no encoder between."""
    import numpy as np

    name, h = task
    size, rows = h*h*16//9*3, []
    today, new = (subprocess.Popen(["ffmpeg", "-nostdin", "-v", "error", "-i", directory/f"{name}-{h}-{p}.mkv", "-f", "rawvideo",
                                    "-pix_fmt", "rgb24", "-"], stdout=subprocess.PIPE) for p in PASSES)
    while (a := today.stdout.read(size)) and (b := new.stdout.read(size)):
        d = np.abs(np.frombuffer(a, "u1").astype("i2")-np.frombuffer(b, "u1"))
        rows.append([float((d.astype("i4")**2).mean()), int(d.max())])
    require(today.wait() == new.wait() == 0 and len(rows) == suite.SHOTS[name][3], f"{name}: not every frame was compared")
    return rows  # squared error and the worst pixel's


def study(directory, files, jobs):
    tasks = [(n, h, first) for n in shots() for h in HEIGHTS for first in moments(n, suite.SHOTS[n][3])]
    with ProcessPoolExecutor(jobs) as pool:
        rows = list(pool.map(measure, tasks, repeat(directory), repeat(files)))
        holds = list(pool.map(hold, shots(), repeat(directory))) if files else repeat(None)
    return [dict(shot=n, package=json.loads(subprocess.check_output([suite.IR, "verify", directory/f"{n}.pldn"]))["package_hash"],
                 rows=[r for t, r in zip(tasks, rows) if t[0] == n], hold=held,
                 bytes={h: {p: (directory/f"{n}-{h}-{p}.mp4").stat().st_size for p in PASSES} for h in HEIGHTS} if files else None)
            for n, held in zip(shots(), holds)]


def score(record, height, groups=None):
    """`groups` is {shot: group}, by default the speed page's. {group: each pass's PSNR over all pixels, share of pixels more than 8 codes off, worst pixel, and the same of the
    error's change to the next frame; and in how many shots the new pass has the smaller squared error}."""
    def db(mses):
        return 10*log10(255**2/mean(mses))

    out = {}
    group = groups.get if groups else renderer_transfer.group
    for g in dict.fromkeys(groups.values()) if groups else renderer_transfer.GROUPS:
        mine = {s["shot"]: [r["passes"] for r in s["rows"] if r["height"] == height and "passes" in r]
                for s in record if group(s["shot"]) == g}
        mine = {n: rows for n, rows in mine.items() if rows}
        if mine:
            pixels = height*height*16//9
            out[g] = dict(shots=len(mine), moments=sum(map(len, mine.values())), better=sum(
                mean(r["coverage2d"]["mse"] for r in rows) < mean(r["tier0"]["mse"] for r in rows) for rows in mine.values()))
            for p in PASSES:
                rows = [r[p] for shot in mine.values() for r in shot]
                out[g][p] = dict(psnr=db(r["mse"] for r in rows), worst=max(r["worst"] for r in rows),
                                 over_ppm=1e6*mean(r["over"] for r in rows)/pixels, step_rms=sqrt(mean(r["step_mse"] for r in rows)),
                                 step_worst=max(r["step_worst"] for r in rows), step_ppm=1e6*mean(r["step_over"] for r in rows)/pixels,
                                 delta_e=max(r["delta_e"] for r in rows))
                if all("file" in r for r in rows):
                    luma, chroma, step = zip(*(r["file"] for r in rows))
                    out[g][p].update(luma=db(luma), chroma=db(chroma), luma_step_rms=sqrt(mean(step)))
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--packages", type=Path, help="build every shot's package into this directory")
    parser.add_argument("--films", type=Path, help="make both renderers' files of this directory's packages")
    parser.add_argument("--measure", type=Path, help="draw all moments of this directory's packages and write quality.json.gz there")
    parser.add_argument("--files", action="store_true", help="and compare each renderer's finished files, made beforehand")
    parser.add_argument("--solids", type=Path, help="on a booked device: the shots with 3D from both renderers, compared, into solids.json there")
    parser.add_argument("--jobs", type=int, default=6)
    args = parser.parse_args()
    if args.packages:
        with ProcessPoolExecutor(args.jobs) as pool:
            list(pool.map(package, shots(), repeat(args.packages)))
    elif args.films:
        films(args.films, shots())
    elif args.solids:
        found = {}
        for name in solids():  # one at a time: a shot's lossless 4K files are many gigabytes
            package(name, args.solids)
            films(args.solids, [name], "--sink", "readback", suffix="mkv")
            with ProcessPoolExecutor(len(HEIGHTS)) as pool:
                for h, rows in zip(HEIGHTS, pool.map(alike, [(name, h) for h in HEIGHTS], repeat(args.solids))):
                    found.setdefault(name, dict(frames=len(rows)))[str(h)] = dict(
                        least_db=round(min(10*log10(255**2/max(r[0], 1e-9)) for r in rows), 1), worst=max(r[1] for r in rows))
            (args.solids/"solids.json").write_text(json.dumps(found, indent=1)+"\n")
            print(name, found[name], flush=True)
            for file in args.solids.glob(f"{name}-*.mkv"):
                file.unlink()
    elif args.measure:
        rows = study(args.measure, args.files, args.jobs)
        (args.measure/"quality.json.gz").write_bytes(gzip.compress(json.dumps(rows, sort_keys=True).encode(), mtime=0))
    else:
        record = json.loads(gzip.decompress(RECORD.read_bytes()))
        print(json.dumps({h: score(record, h) for h in HEIGHTS}, indent=1))
