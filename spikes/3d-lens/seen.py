"""seen.py DIR FRAME EXACT NAME...: what a viewer sees of each form's error in a paused frame (ColorVideoVDP, asked as study 9's seen.py
asks it): 10 is no difference, 9.75 the design's floor. The whole picture, and the three lowest tiles of 90 px, no two of them side by
side. Reads DIR/FRAME.NAME.png from look.py --png."""
import sys, numpy as np, torch, pycvvdp
from PIL import Image
from pycvvdp.display_model import vvdp_display_geometry, vvdp_display_photo_eotf
torch.set_num_threads(6); folder, frame, exact, *names = sys.argv[1:]
SCREEN = 'standard_fhd'; ppd = float(vvdp_display_geometry.load(SCREEN).get_ppd())
def model(w, h): return pycvvdp.cvvdp(display_name=SCREEN, display_photometry=vvdp_display_photo_eotf(200, contrast=1000, E_ambient=250), display_geometry=vvdp_display_geometry((w, h), ppd=ppd), device=torch.device('cpu'), quiet=True)
def load(n): return np.asarray(Image.open(f'{folder}/{frame}.{n}.png')).astype(np.float32)
truth = load(exact); H, W = truth.shape[:2]; tile, whole = model(90, 90), model(W, H)
def score(m, a, b):
    t = lambda v: torch.tensor(np.ascontiguousarray(v / 255)[None], dtype=torch.float32)
    return float(m.predict(t(a), t(b), dim_order='FHWC', frames_per_second=0)[0])
for n in names:
    x = load(n); rows = []
    for cy in np.linspace(45, H - 45, 12).round().astype(int):
        for cx in np.linspace(45, W - 45, 22).round().astype(int):
            at = np.s_[cy - 45:cy + 45, cx - 45:cx + 45]
            if np.abs(x[at] - truth[at]).max() >= 1: rows.append((score(tile, x[at], truth[at]), int(cx), int(cy)))
    low = []
    for r in sorted(rows):
        if all(max(abs(r[1] - q[1]), abs(r[2] - q[2])) > 130 for q in low): low.append(r)
        if len(low) == 4: break
    v = sorted(r[0] for r in rows); print(f"{frame} {n:6s} whole {score(whole, x, truth):.2f}  tiles: lowest", ', '.join(f"{a:.2f} at {b},{c}" for a, b, c in low), f" a tenth below {v[len(v) // 10]:.2f}", flush=True)
