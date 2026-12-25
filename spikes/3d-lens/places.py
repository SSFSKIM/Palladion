# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "scipy", "pillow", "cvvdp==0.5.8"]
# ///
"""places.py NAME...: C12-film-light's seen.py in motion only, over out/one: the whole picture, the worst places in order and where they are. AGAINST: another name than ref. Run in ~/film-light."""
import os, sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path.cwd()/"judge/perf/c11")); sys.path.insert(0, "src")
import stretch, develop
w, h, out = 960, 540, Path("out/one"); score = stretch.viewer(60)
files = lambda n: {int(p.stem): p for p in (out/n).glob("*.f32")}
def read(n):
    v = [np.fromfile(p, np.float32).reshape(h, w, 3) for _, p in sorted(files(n).items())]
    if "+walk" in n: v = [develop.enc(develop.film(x)) for x in v]
    return np.stack([np.clip(np.round(x*255), 0, 255) for x in v]).astype(np.float32)
exact = read(os.environ.get("AGAINST", "ref"))
for name in sys.argv[1:]:
    film = read(name); places = sorted((score(film[stretch.around(y, x)], exact[stretch.around(y, x)]), x, y) for y, x in stretch.tiles(h, w))
    print(f"{name:20} whole {score(film, exact):5.2f} worst {places[0][0]:5.2f} tenth {places[len(places)//10][0]:5.2f} half {places[len(places)//2][0]:5.2f} |", " ".join(f"{s:.2f}@{x},{y}" for s, x, y in places[:12]), flush=True)
