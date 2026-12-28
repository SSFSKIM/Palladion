"""tools/py tools/art5.py [sheet.png] : the one mug of the smithy. It stands where the room has it (art/room.png). In the drawings where she kneels it had wandered:
left of her, or right of her on the bench. Both are taken out here, and where her hair no longer covers the one place, the room's mug is seen through it.
Run after tools/art1.py and tools/near.py. Reads what they leave in keep/v10_source/art and writes girl, far0, far1, near0, near1 in art/."""
import json, sys, shutil
from px import *
import art1
from scipy import ndimage as N
S = D/"keep/v10_source/art"; A = D/"art"
for n in "girl far0 far1 near0 near1".split():
    if not (S/f"{n}.png").exists(): shutil.copy(A/f"{n}.png", S/f"{n}.png")
names = json.loads((A/"names1.json").read_text())["girl"]; room = read(A/"room.png").astype(np.float32)/255
def box(x0, x1, y0, y1, e=4, x=X, y=Y): return ramp(x, x0-e, x0)*(1-ramp(x, x1, x1+e))*ramp(y, y0-e, y0)*(1-ramp(y, y1, y1+e))
def hers(a, k=1, thin=0):
    """Hair and skin, by colour: not the wall, not a mug."""
    s = N.gaussian_filter(a, (.6*k, .6*k, 0)); r, b = s[..., 0], s[..., 2]; m = ramp(r, .27, .38)*ramp((r-b)/np.maximum(r, .05), .34, .46)
    body = N.binary_opening(N.binary_closing(m > .5, iterations=4*k), iterations=5*k); return np.maximum(m, N.gaussian_filter(body.astype(np.float32), .8*k)*(X >= thin))      # left of `thin` single hairs only
def no_right(a):
    """The mug at the doorpost: the wall's boards run upright, so what stands above it goes on down to the bench."""
    up = np.roll(a, 50, 0); z = box(1062, 1108, 425, 471, 3)[..., None]; h = hers(a)*(1-ramp(X, 1061, 1065)); z = z*(1-h[..., None]); return a*(1-z)+up*z
side = 1.2*((Y-430)/38); ring = lambda rx, ry: ((X-1031)/rx)**2+((Y-449)/ry)**2 < 1
mug = (X > 993+side) & (X < 1032-side) & (Y > 429.5) & (Y < 468.5) | ring(13.6, 13.6) & ~ring(8.2, 8.8) & (X > 1030)      # its outline in the room
mug = np.clip(N.gaussian_filter(mug.astype(np.float32), .7), 0, 1)
if __name__ == "__main__":
    g = read(S/"girl.png", "RGBA").copy(); sheet = []
    def show(a, al, back): f = back*(1-al[..., None])+a*al[..., None]; sheet.append(f[320:600, 860:1230])
    for n in "g_kneel j_k_pl g_plunge j_pl_pl2 g_pl2 j_pl2_r1 j_pl2_r1b g_rel1 j_r1_r2 g_rel2".split():
        a, al = art1.girl(n)
        if n in "j_pl2_r1b g_rel1 j_r1_r2 g_rel2": a = no_right(a)
        if n == "g_kneel" or n in "g_rel1 j_r1_r2 g_rel2": z = box(955 if n == "g_kneel" else 990, 1052, 424, 471, 3); h = hers(a, thin=1038)*ramp(X, 1001, 1006) if n == "g_kneel" else hers(a); z = z*(1-(X > 1044)*(Y > 455)) if n == "j_r1_r2" else z; al = al*(1-z)+np.minimum(al, h)*z
        k = names.index(n); y, x = k//8*864, k % 8*896; g[y:y+864, x:x+896] = np.dstack([u8(a), u8(al)])[:, 640:]; show(a, al, room)
    write(A/"girl.png", g)
    f = no_right(read(S/"far0.png").astype(np.float32)/255); gain = np.array([1.02, .92, .84]); m = mug[..., None]; f = f*(1-m)+np.clip(room*gain, 0, 1)*m
    s = .55*N.gaussian_filter(np.roll(mug, (3, 6), (0, 1)), 3)*(1-mug)*(Y < 469); f *= 1-s[..., None]; write(A/"far0.png", f)
    q = read(S/"near0.png", "RGBA").astype(np.float32)/255; a, al = no_right(q[..., :3]), q[..., 3]; z = box(990, 1052, 424, 471, 3); al = al*(1-z)+np.minimum(al, hers(a))*z; write(A/"near0.png", np.dstack([a, al])); show(a, al, f)
    k = 1536/700; yy, xx = (Y+.5)/k+440-.5, (X+.5)/k+330-.5; big = lambda v: N.map_coordinates(v, [yy, xx], order=3, mode="nearest").astype(np.float32)
    f1 = read(S/"far1.png").astype(np.float32)/255; m = np.clip(big(mug), 0, 1)[..., None]; f1 = f1*(1-m)+np.clip(np.stack([big(room[..., c]) for c in range(3)], 2)*gain*[.95, .85, .75], 0, 1)*m; write(A/"far1.png", f1)
    q = read(S/"near1.png", "RGBA").astype(np.float32)/255; z = ramp(X, 1440, 1456)*(1-ramp(Y, 66, 74)); q[..., 3] = q[..., 3]*(1-z)+np.minimum(q[..., 3], hers(q[..., :3], 2))*z; write(A/"near1.png", q)
    sheet.append(f[320:600, 860:1230]); c = np.asarray(Image.fromarray(u8(f1)).crop((1536-740, 0, 1536, 560)).resize((370, 280)), np.float32)/255; sheet.append(c)
    if len(sys.argv) > 1: sheet += [sheet[0]*0]*(-len(sheet) % 3); im = np.vstack([np.hstack(sheet[i:i+3]) for i in range(0, len(sheet), 3)]); Image.fromarray(u8(im)).resize((im.shape[1]*2, im.shape[0]*2), Image.LANCZOS).save(sys.argv[1])
