"""A drawing made later, put into the room as the film's own are: what differs from the empty room, closed and soft at the rim. drawn.py <comp dir> <pictures dir> name=picture ..."""
import sys, numpy as np
from PIL import Image
from scipy import ndimage as N
comp, src, *items = sys.argv[1:]; load = lambda p: np.asarray(Image.open(p).convert("RGB"), np.float32) / 255; room = load(f"{comp}/room.png"); Y, X = np.mgrid[:864, :1536].astype(np.float32); ramp = lambda v, a, b: np.clip((v - a) / (b - a), 0, 1)
for it in items:
    n, p = it.split("="); a = load(f"{src}/{p}.png"); region = ramp(X, 800, 830) * (1 - ramp(X, 722, 730) * (1 - ramp(X, 1046, 1052)) * ramp(Y, 612, 618)); A, B = (N.gaussian_filter(v, (.8, .8, 0)) for v in (a, room)); d = np.full(A.shape[:2], 9., np.float32)
    for dy in range(-2, 3):
        for dx in range(-2, 3): d = np.minimum(d, np.abs(A - np.roll(B, (dy, dx), (0, 1))).max(2))
    m = N.binary_opening(N.binary_closing(np.pad(d * region > .06, 20, mode="edge"), iterations=5)[20:-20, 20:-20]); lab, k = N.label(m); size = N.sum_labels(m, lab, range(k + 1)); m = N.binary_fill_holes((size[lab] >= 2500) & (lab > 0)); al = np.clip(N.gaussian_filter(N.binary_dilation(m).astype(np.float32), 1.2) * 1.35 - .15, 0, 1)
    out = room * (1 - al[..., None]) + a * al[..., None]; u8 = lambda v: np.round(np.clip(v, 0, 1) * 255).astype(np.uint8); Image.fromarray(u8(out)).save(f"{comp}/{n}.png"); Image.fromarray(np.dstack([u8(a), u8(al)])).save(f"{comp}/{n}_cut.png"); print(n, round(float(al.mean()), 3))
