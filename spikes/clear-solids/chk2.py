import numpy as np
for n, names in (("gems", "gu g0 g1 g2 g3"), ("tumbler", "tnone tcells ttruth")):
    r = lambda k: np.fromfile(f"out/{n}/{k}/5.f32", np.float32).reshape(540, 960, 3)*255
    b = lambda d: d.reshape(135, 4, 240, 4, 3).mean((1, 3)); on = np.fromfile(f"out/{n}/exact/5.share", np.float32).reshape(540, 960); on = b(on[..., None]*np.ones(3)) > .5
    for k in names.split(): d = b(r(k)-r("exact")); print(n, k, "whole %.2f clear %.2f mean %.2f other %.2f" % (np.sqrt((d**2).mean()), np.sqrt((d[on]**2).mean()), d[on].mean(), np.sqrt((d[~on]**2).mean())))
