"""seen.py FRAME... --only NAME,...: what a viewer sees of each form's error in a paused frame, by ColorVideoVDP as
perf/c11/stretch.py asks it (branch c11/run-50): 10 is no difference, 9.75 the design's floor. The whole picture; the tile of 90
where it is lowest; the same of the tiles alone that open the second view today; and the next three lowest that don't touch it."""
import sys, numpy as np, torch, pycvvdp
from pycvvdp.display_model import vvdp_display_geometry, vvdp_display_photo_eotf
from look import load, kinds
args = sys.argv[1:]
names = args.pop(args.index('--only') + 1).split(','); args.remove('--only')
torch.set_num_threads(4)
SCREEN = 'standard_fhd'; ppd = float(vvdp_display_geometry.load(SCREEN).get_ppd())
def model(w, h): return pycvvdp.cvvdp(display_name=SCREEN, display_photometry=vvdp_display_photo_eotf(200, contrast=1000, E_ambient=250), display_geometry=vvdp_display_geometry((w, h), ppd=ppd), device=torch.device('cpu'), quiet=True)
tile, whole = model(90, 90), model(1920, 1080)
def score(m, a, b):
    t = lambda v: torch.tensor(np.ascontiguousarray(np.clip(v / 255, 0, 1))[None], dtype=torch.float32)
    return float(m.predict(t(a), t(b), dim_order='FHWC', frames_per_second=0)[0])
for f in args:
    truth, both = load(f, 'truth', 1920, 1080), kinds(f, 1920, 1080) == 2
    print(f, 'whole / worst tile (at) / worst tile that needs both views today (at)')
    for n in names:
        try: x = load(f, n, 1920, 1080)
        except FileNotFoundError: continue
        rows = []
        for cy in np.linspace(45, 1035, 12).round().astype(int):
            for cx in np.linspace(45, 1875, 22).round().astype(int):
                at = np.s_[cy - 45:cy + 45, cx - 45:cx + 45]
                if np.abs(x[at] - truth[at]).max() < 1: continue
                rows.append((score(tile, x[at], truth[at]), (int(cx), int(cy)), both[at].mean() > .1))
        low, moved = min(rows), min([r for r in rows if r[2]], default=(10., None, 1))
        apart = []
        for r in sorted(rows):
            if all(abs(r[1][0] - o[1][0]) > 90 or abs(r[1][1] - o[1][1]) > 90 for o in apart): apart.append(r)
            if len(apart) == 4: break
        print(f'  {n:6s} {score(whole, x, truth):6.3f}  {low[0]:6.3f} {low[1]}  {moved[0]:6.3f} {moved[1]}  then ' + ' '.join(f'{r[0]:.2f} {r[1]}' for r in apart[1:]), flush=True)
