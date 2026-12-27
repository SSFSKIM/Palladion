"""Her sunburn on the two pictures for going near (art/near0.png, art/near1.png), from the painting g_rel2_s. Run once."""
from px import *
from scipy import ndimage as N
from PIL import Image
a, b = load("g_rel2"), load("g_rel2_s")
o, w = (N.gaussian_filter(lin(v), (2., 2., 0))+3e-4 for v in (a, b)); r = np.clip(w/o, .25, 1.9)
redder = N.gaussian_filter(r[..., 0]/np.maximum(r[..., 1], .1), 2.); k = ramp(redder, 1.10, 1.32)*(X > 690)*(1-ramp(Y, 610, 640)*ramp(X, 1060, 1090))
f = 1+(r-1)*k[..., None]
for n, (x0, y0, s) in (("near0", (0, 0, 1.)), ("near1", (330, 440, 700/1536))):
    p = np.asarray(Image.open(D/f"keep/v7_source/art/{n}.png")); v = p.astype(np.float32)/255
    g = np.stack([N.map_coordinates(N.gaussian_filter(f[..., c], .1 if s == 1 else 1.5), [y0+Y*s, x0+X*s], order=1, mode="nearest") for c in range(3)], 2)
    # skin only: the straw of hair and dress is paler than skin in the iron's light
    out = v.copy(); out[..., :3] = enc(lin(v[..., :3])*g); Image.fromarray(u8(out)).save(D/f"art/{n}.png", compress_level=4)
    Image.fromarray(u8(out[..., :3])[::2, ::2]).save(f"/tmp/lil/{n}.png")
