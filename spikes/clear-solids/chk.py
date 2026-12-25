import numpy as np, sys
for n in sys.argv[1:]:
    r = lambda k: np.fromfile(f"out/{n}/{k}/5.f32", np.float32).reshape(540, 960, 3)*255
    b = lambda d: d.reshape(135, 4, 240, 4, 3).mean((1, 3))
    for e in ("exact", "fine"):
        print(f"{n:10} against {e:6}", *(f"{k}: {np.sqrt((b(r(k)-r(e))**2).mean()):5.2f} mean {(r(k)-r(e)).mean():6.2f} |" for k in ("tnone", "tstraight", "tcells", "ttruth")))
