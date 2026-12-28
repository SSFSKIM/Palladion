"""A film from a guide: film.py <guide set> [only=keys] [span=f0:f1] -> out/<set>_guide (the video model's own paint, re-timed) and out/<set>_paint (the paintings' paint on it), at 60 a second.
The author's moments stay; between them the figure goes its way at an even or an easing pace, whatever pace the model had. only=keys: of the paint only that of the key paintings is used, the in-betweens show the way."""
import sys, os, time, numpy as np, torch, torch.nn.functional as F
from shots import *
from PIL import Image
torch.set_grad_enabled(False); D = "cuda"; import faulthandler; faulthandler.dump_traceback_later(70, repeat=True)
which, *more = sys.argv[1:]; opt = dict(a.split("=") for a in more if "=" in a); shot = which.split("_")[0]; box = dict(wipe=(0, 1024), girl=(640, 1536))[shot[:4]]; W, H = box[1] - box[0], 864
Y, X = torch.meshgrid(torch.arange(H, device=D) + .5, torch.arange(W, device=D) + .5, indexing="ij"); G = torch.stack([X, Y]).float()
read = lambda p, crop=False: torch.from_numpy(np.asarray(Image.open(p).convert("RGB"))[:, slice(*box) if crop else slice(None)].copy()).to(D).permute(2, 0, 1).float() / 255
def at(f, p, mode="bilinear"): return F.grid_sample(f[None], torch.stack([p[0] / W * 2 - 1, p[1] / H * 2 - 1], -1)[None], mode=mode, padding_mode="border", align_corners=False)[0]
def blur(x, s):
    if s > 6: k = int(s // 3); y = F.avg_pool2d(x[None], k, ceil_mode=True)[0]; return F.interpolate(blur(y, s / k)[None], x.shape[-2:], mode="bilinear", align_corners=False)[0]
    r = int(3 * s) + 1; k = torch.exp(-torch.arange(-r, r + 1, device=D).float() ** 2 / (2 * s * s)); k = k / k.sum(); n = len(x)
    x = F.conv2d(F.pad(x[None], (r, r, 0, 0), mode="replicate"), k.reshape(1, 1, 1, -1).repeat(n, 1, 1, 1), groups=n); return F.conv2d(F.pad(x, (0, 0, r, r), mode="replicate"), k.reshape(1, 1, -1, 1).repeat(n, 1, 1, 1), groups=n)[0]
from romav2 import RoMaV2
roma = RoMaV2(); roma.apply_setting("precise"); roma.bidirectional = False; roma.H_lr, roma.W_lr, roma.H_hr, roma.W_hr = 640, round(640 * W / H / 16) * 16, H, W
def match(g, p):
    r = roma.match((g[None]).clamp(0, 1), p[None]); w = r["warp_AB"][0].permute(2, 0, 1).float(); o = r["overlap_AB"][0].reshape(1, *w.shape[1:]).float()
    w = F.interpolate(w[None], (H, W), mode="bilinear", align_corners=False)[0]; return torch.stack([(w[0] + 1) * W / 2, (w[1] + 1) * H / 2]), F.interpolate(o[None], (H, W), mode="bilinear", align_corners=False)[0, 0]
from torchvision.models.optical_flow import raft_large, Raft_Large_Weights
raft = raft_large(weights=Raft_Large_Weights.DEFAULT).to(D).eval()
def flow(a, b):
    p = lambda v: F.pad(v[None] * 2 - 1, (0, -W % 8, 0, -H % 8), mode="replicate"); return raft(p(a), p(b))[-1][0][:, :H, :W]
tone = lambda x: torch.stack([x.mean(0), 1.5 * (x[0] - x[1]), 1.5 * (x[1] - x[2])])
def like(p, x):
    """Whether a painted place is what the guide shows there: its tone, against how bright it is there, and its pattern."""
    bp, bx = blur(p, 2.), blur(x, 2.); d = (tone(bp) - tone(bx)).norm(dim=0) / (blur(x.mean(0, keepdim=True), 6.)[0] + .07); t = 1 - ((d - .16) / .22).clamp(0, 1)
    lp, lx = bp.mean(0, keepdim=True), bx.mean(0, keepdim=True); box_ = lambda v: F.avg_pool2d(v[None], 13, 1, 6, count_include_pad=False)[0]; mp, mx = box_(lp), box_(lx)
    vp, vx, c = box_(lp * lp) - mp * mp, box_(lx * lx) - mx * mx, box_(lp * lx) - mp * mx; floor = (.012 * (mx + .05)) ** 2 * 4; ncc = (c + floor) / ((vp + floor) * (vx + floor)).clamp(min=1e-12).sqrt()
    return t * ((ncc[0] - .35) / .35).clamp(0, 1)
def swept(v, w, fw, bw, reach=2):
    """A value of what moves, evened out along its own way through the frames; `w` how much each counts."""
    n = len(v); out = []
    for j in range(n):
        s, t = v[j] * w[j], w[j].clone()
        for way, fl in ((1, fw), (-1, bw)):
            p = G.clone(); k = j
            for d in range(1, reach + 1):
                if not 0 <= k + way < n: break
                p = p + at(fl[k], p); k += way; c = at(w[k], p) * (.6 ** d); x = at(v[k], p); c = c * ((x - v[j]).norm(dim=0, keepdim=True) < 9 if len(v[j]) == 2 else 1); s = s + x * c; t = t + c
        out.append(s / t.clamp(min=1e-4))
    return out

sys.path.insert(0, f"{ROOT}/Practical-RIFE"); from train_log.RIFE_HDv3 import Model
rife = Model(); rife.load_model(f"{ROOT}/Practical-RIFE/train_log", -1); rife.eval(); rife.device()
padded = lambda x: F.pad(x[None], (0, -W % 64, 0, -H % 64), mode="replicate")
def mid(x, y, t): return rife.inference(padded(x), padded(y), t, 1.0)[0, :, :H, :W]
b = beats(shot, "keys" not in which)
if float(opt.get("spread", 0)):  # drawings that change at once stand long and move in a moment; a figure that goes on moving wants a part of the standing for the way in and out
    c, k = list(b), float(opt["spread"])
    for i in range(len(b) - 1):
        if b[i][1] == b[i + 1][1]: h = b[i + 1][0] - b[i][0]; c[i] = (b[i][0] + (min(.14, .25 * h * k) if i else 0), b[i][1]); c[i + 1] = (b[i + 1][0] - (min(.26, .45 * h * k) if i + 2 < len(b) else 0), b[i][1])
    b = c
end = SHOTS[shot][1]; gd = f"{ROOT}/guide/{which}"; key = lambda n: n[:2] in ("s_", "g_"); paintings = {}
def painting(n):
    if n not in paintings: paintings[n] = read(f"{ROOT}/comp/{n}.png", True)
    return paintings[n]
frames, runs = {}, {}
def gapof(a, c):
    """The guide between two paintings, in the order in which the film goes through it, and how far everything has gone at each of its frames."""
    if (a, c) not in runs:
        back = not os.path.isdir(f"{gd}/{a}__{c}"); d = f"{gd}/{c}__{a}" if back else f"{gd}/{a}__{c}"; f = sorted(x for x in os.listdir(d) if x[:2].isdigit()); g = [read(f"{d}/{x}") for x in (f[::-1] if back else f)]
        g[0], g[-1] = painting(a), painting(c); step = []
        for x, y in zip(g, g[1:]): v = flow(x, y).norm(dim=0).flatten(); step.append(float(v.topk(v.numel() // 25).values.mean()))
        runs[a, c] = g, np.concatenate([[0], np.cumsum(np.maximum(step, .05))])
    return runs[a, c]
def path(a, c):
    """Where the film leaves paintings out, going back over a way it has come, it goes through them."""
    ways, near = [[a]], {}
    for d in os.listdir(gd): x, y = d.split("__"); near.setdefault(x, []).append(y); near.setdefault(y, []).append(x)
    while ways:
        w = ways.pop(0)
        if w[-1] == c: return w
        ways += [w + [n] for n in near.get(w[-1], ()) if n not in w]
full = [b[0]]
for (t0, p), (t1, q) in zip(b, b[1:]):
    w = path(p, q) if p != q else [p, q]
    if len(w) > 2:
        L = np.cumsum([0] + [gapof(x, y)[1][-1] for x, y in zip(w, w[1:])]); full += [(t0 + (t1 - t0) * float(l / L[-1]), n) for l, n in zip(L[1:-1], w[1:-1])]
    full.append((t1, q))
b = full
# the way through the whole shot: how far it has gone at each of the author's moments, with a stop where a painting is held and where it goes back
T, S, stop = [b[0][0]], [0.0], [True]
for i, ((t0, p), (t1, q)) in enumerate(zip(b, b[1:])): T.append(t1); S.append(S[-1] + (gapof(p, q)[1][-1] if p != q else 0)); back = i + 2 < len(b) and b[i + 2][1] == p; stop.append(p == q or i + 2 >= len(b) or b[i + 2][1] == q or back)
stop[0] = True; T, S = np.array(T), np.array(S); slope = np.zeros(len(T)); d = np.diff(S) / np.maximum(np.diff(T), 1e-6)
for i in range(1, len(T) - 1):
    if not stop[i] and d[i - 1] > 0 and d[i] > 0: h0, h1 = T[i] - T[i - 1], T[i + 1] - T[i]; w0, w1 = 2 * h1 + h0, h1 + 2 * h0; slope[i] = (w0 + w1) / (w0 / d[i - 1] + w1 / d[i])
def gone(t):
    i = min(int(np.searchsorted(T, t + 1e-6, side="right")) - 1, len(T) - 2); h = T[i + 1] - T[i]; u = (t - T[i]) / h; k = S[i + 1] - S[i]
    return i, float(np.clip(((2 * u ** 3 - 3 * u ** 2 + 1) * 0 + (u ** 3 - 2 * u ** 2 + u) * h * slope[i] + (3 * u ** 2 - 2 * u ** 3) * k + (u ** 3 - u ** 2) * h * slope[i + 1]), 0, k))
fs = list(range(int(np.ceil(end * 60 - 1e-6)))); fs = list(range(*map(int, opt["span"].split(":")))) if "span" in opt else fs
og, op = (f"{ROOT}/out/{which}_{k}{opt.get('tag', '')}" for k in ("guide", "paint" + ("_keys" if opt.get("only") else ""))); [os.makedirs(o, exist_ok=True) for o in (og, op)]
whole = {}
def save(r, o, f, p):
    if p not in whole: whole[p] = np.asarray(Image.open(f"{ROOT}/comp/{p}.png").convert("RGB"))
    v = whole[p].copy(); v[:, box[0]:box[1]] = (r.clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy(); Image.fromarray(v).save(f"{o}/{f:04d}.png", compress_level=1)
t0 = time.time(); shots, run, widest = [], [], 0
for f in fs:  # the guide at the film's own frames
    i, k = gone(f / 60); (_, p), (_, q) = b[i], b[i + 1]
    if f"{p}__{q}" in opt.get("hold", "").split(","): p = q = p if k < gapof(p, q)[1][-1] / 2 else q  # nobody knows the way here: the drawings themselves, one and then the other
    if p == q or k < .02: g, tau = painting(p), 0.0
    else:
        G_, L = gapof(p, q); tau = k / L[-1]; j = min(int(np.searchsorted(L, k, side="right")) - 1, len(G_) - 2); u = (k - L[j]) / (L[j + 1] - L[j]); widest = max(widest, (L[j + 1] - L[j])); g = G_[j] if u < .04 else G_[j + 1] if u > .96 else mid(G_[j], G_[j + 1], float(u))
    shots.append((f, i, p, q, tau, g)); save(g, og, f, p)
import json; json.dump(dict(shares=[(r[0], r[2], r[3], round(r[4], 3)) for r in shots], far={f"{p}__{q}": round(float(v[1][-1]), 1) for (p, q), v in runs.items()}), open(f"{op}.json", "w"))
print("guide", len(shots), "frames; the widest step it had to fill", round(widest, 1), "px;", round(time.time() - t0, 1), "s", flush=True)
def sources(i, tau):
    """Whose paint: of the two paintings it lies between, or of the two keys; and how far it has gone from the one to the other."""
    if not opt.get("only"): return b[i][1], b[i + 1][1], tau
    lo = i
    while lo > 0 and not key(b[lo][1]): lo -= 1
    hi = i + 1
    while hi < len(b) - 1 and not key(b[hi][1]): hi += 1
    L = [S[k + 1] - S[k] for k in range(lo, hi)]; return b[lo][1], b[hi][1], (sum(L[:i - lo]) + tau * L[i - lo]) / max(sum(L), 1e-6)
def paint(run):
    """A run of frames between two paintings."""
    fr = [r[0] for r in run]; g = [r[1] for r in run]; (p, q) = run[0][2]; n = len(g); fw = [flow(g[j], g[j + 1]) for j in range(n - 1)] + [None]; bw = [None] + [flow(g[j], g[j - 1]) for j in range(1, n)]; sides = []
    for P in (painting(p), painting(q)):
        F_, w = [], []
        for x in g: f, sure = match(x, P); F_.append(f); w.append(blur((sure * like(at(P, f), x))[None], 1.5) + 1e-4)
        F_ = swept(F_, w, fw, bw); q_ = [like(at(P, f), x) for f, x in zip(F_, g)]  # asked again of what is painted in the end
        w = [blur(-F.max_pool2d(-(u * (v[0] * 1.6).clamp(0, 1))[None, None], 5, 1, 2)[0], 1.5) for u, v in zip(q_, w)]
        steady = swept(w, [torch.ones_like(x) for x in w], fw, bw); sides.append((P, F_, [torch.minimum(u, v * 1.3) for u, v in zip(w, steady)]))
    low = 1.0
    for j in range(n):
        s = run[j][3]; e = s * s * (3 - 2 * s); (P, Fa, wa), (Q, Fb, wb) = sides; x, y = at(P, Fa[j], "bicubic"), at(Q, Fb[j], "bicubic"); ca, cb = wa[j].clamp(0, 1), wb[j].clamp(0, 1)
        ka, kb = ca * (1 - e), cb * e; have = ((torch.maximum(ca, cb) - .12) / .4).clamp(0, 1); al = (ka + kb).clamp(min=1e-5); ka, kb = ka / al, kb / al
        m = x * ka + y * kb; hx, hy = x - blur(x, 3), y - blur(y, 3); hm = hx * ka + hy * kb; pw = lambda h: blur((h * h).mean(0, keepdim=True), 4).sqrt(); m = m + hm * (((pw(hx) * ka + pw(hy) * kb) / pw(hm).clamp(min=2e-3)).clamp(1, 1.7) - 1)
        near = blur(have, 24); off = blur((m - g[j]) * have, 24) / near.clamp(min=.02); own = g[j] + off * (near / .2).clamp(0, 1); r = m * have + own * (1 - have); low = min(low, float(have.mean())); save(r, op, fr[j], p)
    print(p, q, n, "frames, painted from the paintings", round(low, 3), round(time.time() - t0, 1), "s", flush=True)
for f, i, p, q, tau, g in shots + [(None, None, None, None, None, None)]:
    if f is not None and (p == q or tau <= 0): src = None
    elif f is not None: u, v, s = sources(i, tau); src = (u, v)
    if run and (f is None or src != run[0][2] or run[-1][3] > s): paint(run); run = []
    if f is None: break
    if src is None:
        if opt.get("only") and not key(p): u, v, s = sources(i, 0.0); src = (u, v); run.append((f, g, src, s)); continue
        save(painting(p), op, f, p)
    else: run.append((f, g, src, s))
print(which, "done", round(time.time() - t0, 1), "s", round(torch.cuda.max_memory_allocated() / 1e9, 1), "GB")
