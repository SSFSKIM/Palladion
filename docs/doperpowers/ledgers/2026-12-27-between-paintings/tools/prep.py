"""What the film shows of each painting: him in the room's left part under one soft mask, her cut out, over the empty room. comp/<name>.png"""
import json, os, sys, numpy as np
from PIL import Image
from shots import *
os.makedirs(f"{ROOT}/comp", exist_ok=True)
Y, X = np.mgrid[:864, :1536].astype(np.float32)
ramp = lambda v, a, b: np.clip((v - a) / (b - a), 0, 1)
m = ((1 - ramp(X, 880, 1000)) * (1 - ramp(X, 716, 726) * ramp(Y, 606, 616)))[..., None]
base, names = load("base0"), json.load(open(f"{ROOT}/src/names1.json"))["girl"]
atlas = Image.open(f"{ROOT}/src/girl_atlas.png")
save = lambda a, n: Image.fromarray(np.round(np.clip(a, 0, 1) * 255).astype(np.uint8)).save(f"{ROOT}/comp/{n}.png")
him = lambda n: base * (1 - m) + load(n) * m
for n in dict.fromkeys(n for _, n in WIPE): save(him(n), n)
room = him("s_see"); save(room, "room")
for n in dict.fromkeys(n for _, n in GIRL):
    i = names.index(n); c = np.asarray(atlas.crop((i % 8 * 896, i // 8 * 864, i % 8 * 896 + 896, i // 8 * 864 + 864)).convert("RGBA"), np.float32) / 255
    out, al = room.copy(), np.zeros((864, 1536, 1), np.float32)
    out[:, 640:] = out[:, 640:] * (1 - c[..., 3:]) + c[..., :3] * c[..., 3:]; al[:, 640:] = c[..., 3:]
    save(out, n); Image.fromarray(np.round(np.dstack([np.pad(c[..., :3], ((0, 0), (640, 0), (0, 0))), al]) * 255).astype(np.uint8)).save(f"{ROOT}/comp/{n}_cut.png")
print(len(os.listdir(f"{ROOT}/comp")))
