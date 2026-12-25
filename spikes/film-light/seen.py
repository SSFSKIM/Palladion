# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "scipy", "pillow", "cvvdp==0.5.8"]
# ///
"""seen.py W H OUT NAME...: each film OUT/NAME/*.f32 beside OUT/ref as a viewer meets them, by perf/c11/stretch.py's own ColorVideoVDP: the whole picture and its worst
place (90 pixels, the eye at rest), in motion; the same of what flickers or crawls by itself (stretch.py's parts(): the exact pictures with the film's error but for what a pixel has of it
all along); the same for the frame that is worst when paused. The pictures are rounded to 8 bits. AGAINST: another name than ref. SKIP=1: not the paused ones."""
import json, os, sys, time
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parent.parent/"judge/perf/c11"))
import stretch
w, h, out = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3])
score = stretch.viewer(60)
files = lambda n: {int(p.stem): p for p in (out/n).glob("*.f32")}
def read(paths): return np.stack([np.clip(np.round(np.fromfile(p, np.float32).reshape(h, w, 3)*255), 0, 255) for p in paths]).astype(np.float32)
base = files(os.environ.get("AGAINST", "ref")); kept = {}
print(f"{'':20}{'frames':>7}{'whole':>8}{'worst':>8}  at{'':12}{'tenth':>7}{'moves':>8}{'worst':>8}{'paused':>8}{'worst':>8}", flush=True)
for name in sys.argv[4:]:
    own = files(name); frames = sorted(own.keys() & base.keys()); key = tuple(frames)
    if key not in kept: kept = {key: read([base[f] for f in frames])}
    exact, film = kept[key], read([own[f] for f in frames])
    places = sorted((score(film[stretch.around(y, x)], exact[stretch.around(y, x)]), x, y) for y, x in stretch.tiles(h, w))
    line = f"{name:20}{len(frames):7}{score(film, exact):8.2f}{places[0][0]:8.2f}  {places[0][1]:4},{places[0][2]:<9}{places[len(places)//10][0]:7.2f}"
    if len(frames) > 1: moves = stretch.least(exact, exact+(film-exact)-np.median(film-exact, 0), 60); line += f"{moves['whole']:8.2f}{moves['place']:8.2f}"
    if not os.environ.get("SKIP"):
        still = [score(film[t:t+1], exact[t:t+1]) for t in range(len(frames))]; t = int(np.argmin(still))
        line += f"{still[t]:8.2f}{min(score(film[t:t+1][stretch.around(y, x)], exact[t:t+1][stretch.around(y, x)]) for y, x in stretch.tiles(h, w)):8.2f}"
    print(line, flush=True)
