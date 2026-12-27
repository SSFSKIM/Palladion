"""The level that a thing of ours is held against: the thing alone drawn as a real one into our own frame, with everything about it as it was.

    python3 real.py subjects.toml shots.json rabbit=frame.png ... [--seeds 1,2]     -> made/<name>/real-<seed>.png, ours.png of the same size
"""
import argparse
import json
import shutil
import sys
import tomllib
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "gen-things")]
import onto  # noqa: E402
from comfy import ROOT, Comfy  # noqa: E402
from repaint import redrawn  # noqa: E402

SAY = (
    "The first picture is a frame of a feature film in which {what} is a computer model. Replace it by a real one, photographed in that same place: exactly the same position, outline, pose, size and framing, the same light from "
    "the window at the left and from behind, the same shadow. Its surface gets all the real fine detail, translucency and shine that such a thing has, as in the second picture. Everything else in the frame stays as it is."
)
WIDE, HIGH = 1536, 864
a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
a.add_argument("words", type=Path), a.add_argument("shots", type=Path), a.add_argument("frames", nargs="+"), a.add_argument("--seeds", default="1,2")
a = a.parse_args()
who, shots = tomllib.loads(a.words.read_text()), json.loads(a.shots.read_text())
with Comfy(card_gb=8) as comfy:
    for f in a.frames:
        n, frame = f.split("=")
        s, folder = shots[n][0], HERE / "made" / n
        ours = Image.open(frame).convert("RGB").resize((WIDE, HIGH), Image.LANCZOS)
        ours.save(folder / "ours.png"), ours.save(ROOT / "in" / f"{n}-frame.png"), shutil.copy(ROOT / f"tmp/th/{n}.png", ROOT / "in" / f"{n}-first.png")
        d = np.load(folder / "thing.npz")
        q = onto.seen(d["points"], *onto.looking(s["eye"], s["to"], s["half"]))
        there = onto.shown(q[:, :2] * WIDE, q[:, 2], d["faces"], WIDE)[0] >= 0
        from scipy.ndimage import binary_dilation, gaussian_filter
        there = binary_dilation(there[(WIDE - HIGH) // 2 : (WIDE + HIGH) // 2], iterations=WIDE // 64)
        soft = gaussian_filter(there.astype(np.float32), 4)
        Image.fromarray(np.repeat((soft * 255).astype(np.uint8)[..., None], 3, 2)).save(ROOT / "in" / f"{n}-frame-mask.png")
        for seed in map(int, a.seeds.split(",")):
            g, (out,) = redrawn(SAY.format(what=who[n].get("called", who[n]["is"])), f"{n}-frame.png", [f"{n}-first.png"], f"{n}-frame-mask.png", seed, f"real/{n}", WIDE, HIGH, cut=False)
            new = np.asarray(Image.open(comfy.run(g)[out][0]).convert("RGB"), np.float32)
            both = np.asarray(ours, np.float32) * (1 - soft[..., None]) + new * soft[..., None]
            Image.fromarray(both.astype(np.uint8)).save(folder / f"real-{seed}.png")
            print(n, seed, flush=True)
