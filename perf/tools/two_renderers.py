"""How far apart the two renderers' pictures of the same frames are, over every example and every shot of C11's library.

    tools/env python3 -u -B -m perf.tools.two_renderers NEW_DIRECTORY [--presets preview,master-1080p] [--scenes flask,gears] [--frames 5] [--exact 8]

Each frame is drawn by the renderer it names, so a refusal is an error and is counted. A row a frame: the largest difference
of a channel and where, pixels in a million over 2 and over 8 codes, the PSNR, and that of the worst tile of 32 pixels, which
the materializer reads (perceptual.py: a paid clip whose input has a tile under 40 dB is stale). The pictures of the frames
that differ by more than 8 codes stay in the directory. Untimed. `--exact N` then says which renderer is right: it takes
the N scenes with the largest differences, draws the worst frame of each four times as wide and high by both, averages that
down as the exact picture and gives each renderer's error to it, over the frame and where the two differ by more than 8 codes.
It says how far the two large pictures are apart, which is what "exact" is good for. Frames with 3D in them have none: their
samples are averaged as light, and a picture's codes are not. It builds nothing but the packages: palladiond and
palladion must be there."""
import argparse
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

import numpy as np

from perf.c11 import renderer_quality, suite

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/"python/palladion_materializer/src"))
from palladion_materializer import perceptual  # noqa: E402

CLI = suite.BIN/"palladion"


def scenes():
    return [f"{kind}/{d.name}" for kind, root in (("example", ROOT/"examples"), ("library", ROOT/"perf/c11/library"))
            for d in sorted(root.iterdir()) if (d/"scene.py").exists() or (kind == "library" and d.is_dir() and not d.name.startswith("_"))]


def package(scene, out, env):
    """The scene's package, or None with the reason printed."""
    kind, name = scene.split("/")
    built = out/f"{kind}-{name}.pldn"
    try:
        if kind == "library":
            renderer_quality.package(name, out)
            (out/f"{name}.pldn").rename(built)
            return built
        with tempfile.TemporaryDirectory() as t:
            r = subprocess.run([sys.executable, ROOT/"examples"/name/"scene.py", "--build", "--out", t], env=env, capture_output=True, text=True)
            files = sorted(Path(t).glob("*.pldn"))
            if files:
                built.write_bytes(files[0].read_bytes())
                return built
            reason = r.stderr
    except Exception as e:  # a scene that does not build here is named and passed over
        reason = repr(e)
    print(scene, "NO PACKAGE", reason.strip()[-200:], flush=True)
    return None


def frame(built, preset, i, png, renderer, env):
    return subprocess.run([CLI, "frame", built, "--preset", preset, "--frame", str(i), "--png", png, "--no-cache"],
                          env=dict(env, PALLADION_FRAME_PATH=renderer), capture_output=True, text=True)


def length(built, out, env):
    """A frame past the end is refused with the package's length."""
    said = frame(built, "preview", 99999999, out/"past.png", "present", env).stderr
    return int(re.search(r"outside the scene's (\d+) frames", said)[1])


def pixels(png):
    w, h = (int.from_bytes(png.read_bytes()[a:a+4], "big") for a in (16, 20))
    raw = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-i", png, "-f", "rawvideo", "-pix_fmt", "rgba", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(h, w, 4)


def apart(a, b):
    d = np.abs(a.astype(int) - b).max(axis=2)
    mse = float(((a[..., :3].astype(int) - b[..., :3]) ** 2).mean())
    y, x = np.unravel_index(d.argmax(), d.shape)
    return dict(max=int(d.max()), at=[int(x), int(y)], over2=float((d > 2).mean()*1e6), over8=float((d > 8).mean()*1e6),
                psnr=10*math.log10(255**2/mse) if mse else math.inf, tile=perceptual.min_tile_psnr(a[..., :3], b[..., :3]))


def exact(row, out, env):
    kind, name = row["scene"].split("/")
    stem, i, scale = f"{kind}-{name}", row["frame"], 4
    head = f"exact  {row['scene']} {row['preset']} frame {i}"
    if row["3d"]:
        return print(f"{head}: has 3D in it, not judged", flush=True)
    drawn = {r: pixels(out/f"{stem}-{row['preset']}-{i}-{r}.png")[..., :3].astype(float) for r in ("present", "loop")}
    h, w = drawn["loop"].shape[:2]
    large = []
    for r in drawn:
        png = out/"large.png"
        done = subprocess.run([CLI, "frame", out/f"{stem}.pldn", "--preset", row["preset"], "--size", f"{w*scale}x{h*scale}", "--frame", str(i),
                               "--png", png, "--no-cache"], env=dict(env, PALLADION_FRAME_PATH=r), capture_output=True, text=True)
        if done.returncode:
            return print(f"{head}: {r} refuses it at {w*scale}x{h*scale}: {done.stderr.strip()[-300:]}", flush=True)
        large.append(pixels(png)[..., :3].astype(float).reshape(h, scale, w, scale, 3).mean(axis=(1, 3)))
        png.unlink()
    true = (large[0]+large[1])/2
    far = np.abs(drawn["loop"]-drawn["present"]).max(axis=2) > 8
    said = []
    for r, a in drawn.items():
        e = np.abs(a-true)
        said.append(f"{r} {math.sqrt((e**2).mean()):.3f} rms, {e.max(axis=2)[far].mean():.1f} there and {e.max(axis=2)[far].max():.1f} at most")
    print(f"{head}, {int(far.sum())} pixels apart by over 8 and the large pictures by {np.abs(large[0]-large[1]).max(axis=2)[far].max():.1f}: "
          f"{'; '.join(said)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--presets", default="preview,master-1080p")
    parser.add_argument("--scenes", help="names, comma separated")
    parser.add_argument("--frames", type=int, default=5)
    parser.add_argument("--exact", type=int, default=0, metavar="N")
    a = parser.parse_args()
    a.directory.mkdir(parents=True)
    out = a.directory.resolve()
    began = time.monotonic()
    rows, refused = [], 0
    with tempfile.TemporaryDirectory(prefix="two-renderers-", dir="/tmp") as root:  # a daemon of its own: a short path, as its socket needs
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(suite.BIN/"palladiond"),
                   PALLADION_DAEMON_IDLE_EXIT="60")
        os.environ.update({k: v for k, v in env.items() if k.startswith("PALLADION_")})
        try:
            for scene in scenes():
                if a.scenes and scene.split("/")[1] not in a.scenes.split(","):
                    continue
                built = package(scene, out, env)
                if not built:
                    continue
                total = length(built, out, env)
                for preset in a.presets.split(","):
                    for k in range(a.frames):
                        i = int(total*(k+.5)/a.frames)
                        pngs = [out/f"{built.stem}-{preset}-{i}-{r}.png" for r in ("present", "loop")]
                        for png, renderer in zip(pngs, ("present", "loop"), strict=True):
                            r = frame(built, preset, i, png, renderer, env)
                            if r.returncode:
                                refused += 1
                                print(scene, preset, i, renderer, "REFUSED", r.stderr.strip()[-300:], flush=True)
                                break
                        else:
                            row = {"scene": scene, "preset": preset, "frame": i, "3d": json.loads(r.stdout)["tier1"], **apart(*map(pixels, pngs))}
                            rows.append(row)
                            print(json.dumps(row), flush=True)
                            if row["max"] <= 8:
                                for png in pngs:
                                    png.unlink()
            (out/"rows.json").write_text(json.dumps(rows))
            worst = {}
            for r in rows:
                if r["max"] > 8 and r["max"] > worst.get(r["scene"], r | {"max": 0})["max"]:
                    worst[r["scene"]] = r
            for r in sorted(worst.values(), key=lambda r: -r["max"])[:a.exact]:
                exact(r, out, env)
        finally:
            for renderer in ("present", "loop"):  # a daemon each
                subprocess.run([CLI, "daemon", "stop"], env=dict(env, PALLADION_FRAME_PATH=renderer), capture_output=True)
    print(f"{len(rows)} pairs, {refused} refused, {time.monotonic()-began:.0f} s; tiles under 40 dB in {sum(r['tile'] < 40 for r in rows)} of them")
    for key, pick in dict(max=max, over8=max, psnr=min, tile=min).items() if rows else ():
        r = pick(rows, key=lambda r: r[key])
        print(f"worst {key:6} {r[key]:8.2f}  {r['scene']} {r['preset']} frame {r['frame']}")


if __name__ == "__main__":
    main()
