"""E2 analysis (MacBook, numpy only): for each case and alpha = k/240, where each candidate cut of the
engine's full sampling ends and what it draws, against the release's partial curve (E1) and against
trunk's reveal frame (E2). Distances in pixels at 1080p (135 px a unit)."""
import gzip, json, sys
import numpy as np

HERE = sys.argv[1]
E1 = {c["name"]: c for c in json.load(open(f"{HERE}/e1_release.json"))}
E2 = json.load(gzip.open(f"{HERE}/e2_engine.json.gz"))
PX = 135.0
TOL = 8.0 / 65536
HALF_PI = np.pi / 2
FN = {"sin default axes": np.sin, "x^2 foundation axes (workload arm)": lambda x: x * x, "sin, short last curve": np.sin,
      "tan, no breaks declared": np.tan, "tan, breaks declared": np.tan, "tan, breaks declared, dt 0.1": np.tan,
      "1/x, break declared": lambda x: 1 / x, "exp(x) steep": np.exp}
WIN = 4.6  # |y| window for whole-picture distances: just past the frame (half height 4)

def runs_of(path):
    """A path's runs as (n, 2) arrays (MoveTo = 0 starts one)."""
    P = np.array(path["points"]).reshape(-1, 2)
    starts = [i for i, v in enumerate(path["verbs"]) if v in (0, "MoveTo")] + [len(P)]
    return [P[a:b] for a, b in zip(starts, starts[1:]) if b - a >= 1]

def piecewise(knots, a):
    a = min(max(a, 0.0), 1.0)
    segs = [(a0, v0, a1, v1) for (a0, v0), (a1, v1) in zip(knots, knots[1:]) if a1 > a0]
    for a0, v0, a1, v1 in segs:
        if a < a1:
            w = (a - a0) / (a1 - a0); return v0 * (1 - w) + v1 * w
    a0, v0, a1, v1 = segs[-1]; w = (a - a0) / (a1 - a0); return v0 * (1 - w) + v1 * w

def dense(runs, per=8):
    out = []
    for R in runs:
        if len(R) == 1: out.append(R); continue
        w = np.linspace(0, 1, per, endpoint=False)[None, :, None]
        seg = R[:-1, None, :] * (1 - w) + R[1:, None, :] * w
        out.append(np.vstack([seg.reshape(-1, 2), R[-1:]]))
    return np.vstack(out) if out else np.zeros((0, 2))

def window(runs):
    """The runs' segments cut to |y| <= WIN, as one (m, 2, 2) array of segments: far excursions enter no distance."""
    segs = []
    for R in runs:
        if len(R) < 2: continue
        p, q = R[:-1], R[1:]
        ok = np.isfinite(p).all(1) & np.isfinite(q).all(1)
        p, q = p[ok], q[ok]
        dy = q[:, 1] - p[:, 1]
        with np.errstate(divide="ignore", invalid="ignore"):
            w0 = np.where(dy != 0, (-WIN - p[:, 1]) / dy, np.where(abs(p[:, 1]) <= WIN, -np.inf, np.inf))
            w1 = np.where(dy != 0, (WIN - p[:, 1]) / dy, np.where(abs(p[:, 1]) <= WIN, np.inf, -np.inf))
        lo = np.clip(np.minimum(w0, w1), 0, 1); hi = np.clip(np.maximum(w0, w1), 0, 1)
        keep = hi > lo
        keep |= (dy == 0) & (abs(p[:, 1]) <= WIN)
        lo = np.where((dy == 0), 0.0, lo); hi = np.where((dy == 0), 1.0, hi)
        d = q - p
        segs.append(np.stack([p + lo[:, None] * d, p + hi[:, None] * d], axis=1)[keep])
    return np.concatenate(segs) if segs else np.zeros((0, 2, 2))

def dense_segs(S, per=8):
    w = np.linspace(0, 1, per + 1)[None, :, None]
    return (S[:, None, 0, :] * (1 - w) + S[:, None, 1, :] * w).reshape(-1, 2)

def dist_segs(points, S):
    a, d = S[:, 0], S[:, 1] - S[:, 0]
    L2 = (d * d).sum(1); L2 = np.where(L2 > 0, L2, 1.0)
    best = np.empty(len(points))
    for lo in range(0, len(points), 2048):
        p = points[lo:lo + 2048]
        w = np.clip(((p[:, None, :] - a[None]) * d[None]).sum(2) / L2[None], 0, 1)
        c = a[None] + w[..., None] * d[None]
        best[lo:lo + 2048] = np.hypot(p[:, None, 0] - c[..., 0], p[:, None, 1] - c[..., 1]).min(1)
    return best

def dist_to(points, runs):
    """Each point's distance to the polyline `runs`."""
    best = np.full(len(points), np.inf)
    for R in runs:
        if len(R) == 1:
            best = np.minimum(best, np.hypot(*(points - R[0]).T)); continue
        a, b = R[:-1], R[1:]
        d = b - a
        L2 = (d * d).sum(1); L2 = np.where(L2 > 0, L2, 1.0)
        for lo in range(0, len(points), 4096):
            p = points[lo:lo + 4096]
            w = np.clip(((p[:, None, :] - a[None]) * d[None]).sum(2) / L2[None], 0, 1)
            c = a[None] + w[..., None] * d[None]
            best[lo:lo + 4096] = np.minimum(best[lo:lo + 4096], np.hypot(p[:, None, 0] - c[..., 0], p[:, None, 1] - c[..., 1]).min(1))
    return best

def hausdorff(A, B):
    A, B = window(A), window(B)
    if len(A) == 0 and len(B) == 0: return 0.0
    if len(A) == 0 or len(B) == 0: return float("nan")
    return max(dist_segs(dense_segs(A), B).max(), dist_segs(dense_segs(B), A).max())

def manim_partial(full, N, a):
    """The release's curve at alpha: whole cubics 0..k-1 and cubic k to its residue (pointwise_become_partial)."""
    full = np.array(full).reshape(-1, 4, 2)
    if a >= 1: k, r = N - 1, 1.0
    else: k = int(a * N); r = a * N - k
    w = np.linspace(0, 1, 17)[:, None]
    def cubic(c, upto=1.0):
        t = w * upto
        return (1 - t) ** 3 * c[0] + 3 * (1 - t) ** 2 * t * c[1] + 3 * (1 - t) * t * t * c[2] + t ** 3 * c[3]
    runs, cur = [], []
    for i in range(k + 1):
        pts = cubic(full[i], 1.0 if i < k else r)
        if i > 0 and not np.allclose(full[i][0], full[i - 1][3]):   # a new subpath
            runs.append(np.vstack(cur)); cur = []
        cur.append(pts)
    runs.append(np.vstack(cur))
    return runs

def cut_parameter(F, t_of, t_end, fn, ox, oy, ux, uy, exact=True):
    """The full sampling's vertices up to parameter t_end, then the curve's own point there (when it lies
    inside a run), else nothing more."""
    out = []
    for R in F:
        ts = t_of(R[:, 0])
        if ts[0] > t_end: break
        n = int(np.searchsorted(ts, t_end, side="right"))
        if n >= len(R): out.append(R); continue
        y = fn(t_end)
        if exact: e = np.array([ox + ux * t_end, oy + uy * y])
        else:
            w = (t_end - ts[n - 1]) / (ts[n] - ts[n - 1]); e = R[n - 1] + w * (R[n] - R[n - 1])
        out.append(np.vstack([R[:n], e[None]]) if np.isfinite(e).all() else R[:n])
        break
    return out

def cut_proportion(F, a):
    """Proportion of the sampling's segments (the engine's Proportion trim on a polyline)."""
    n = sum(len(R) - 1 for R in F); x = a * n; k = min(int(x), n - 1); r = x - k
    out, c = [], 0
    for R in F:
        m = len(R) - 1
        if k >= c + m: out.append(R); c += m; continue
        i = k - c
        out.append(np.vstack([R[:i + 1], (R[i] + r * (R[i + 1] - R[i]))[None]]))
        break
    return out

def cut_arclength(F, a):
    L = [np.hypot(*np.diff(R, axis=0).T) for R in F]
    total = sum(l.sum() for l in L); x = a * total
    out = []
    for R, l in zip(F, L):
        if x >= l.sum(): out.append(R); x -= l.sum(); continue
        c = np.cumsum(l); i = int(np.searchsorted(c, x, side="right")); i = min(i, len(l) - 1)
        before = c[i - 1] if i else 0.0
        r = (x - before) / l[i] if l[i] > 0 else 0.0
        out.append(np.vstack([R[:i + 1], (R[i] + r * (R[i + 1] - R[i]))[None]]))
        break
    return out

def end_of(runs): return runs[-1][-1] if runs else None

REG = [0.1, 0.25, 0.5, 0.75, 0.9, 1.0]
report = []
for case in E2:
    name = case["name"]; rel = E1[name]; fn = FN[name]
    ox, oy, ux, uy = *case["origin"], case["ux"], case["uy"]
    t_of = lambda x, ox=ox, ux=ux: (x - ox) / ux
    F = runs_of(case["full"]["1.0"])
    rows = {r["alpha"]: r for r in rel["rows"]}
    N = rel["N"]
    acc = {k: [] for k in ("param", "param_lerp", "uniform", "proportion", "arclength", "trunk")}
    hd = {k: [] for k in ("param", "trunk", "proportion", "arclength")}
    pt = []      # proposal against trunk's frame, both the engine's
    endbits = 0
    worst = {}
    for k in range(1, 241):
        a = k / 240
        r = rows[a]; M_end = np.array(r["end"])
        T = runs_of(case["reveal"][k])
        t_end = piecewise(case["knots"], a)
        cand = dict(param=cut_parameter(F, t_of, t_end, fn, ox, oy, ux, uy),
                    param_lerp=cut_parameter(F, t_of, t_end, fn, ox, oy, ux, uy, exact=False),
                    uniform=cut_parameter(F, t_of, case["t_min"] + a * (case["t_max"] - case["t_min"]), fn, ox, oy, ux, uy),
                    proportion=cut_proportion(F, a), arclength=cut_arclength(F, a), trunk=T)
        visible = abs(M_end[1]) <= 4.0
        for key, runs in cand.items():
            e = end_of(runs)
            if e is None or not visible or abs(e[1]) > 4.0: continue
            d = float(np.hypot(*(e - M_end))) * PX
            acc[key].append((d, a))
        M = manim_partial(rel["full_points"], N, a)
        for key in hd:
            hd[key].append((hausdorff(cand[key], M) * PX, a))
        pt.append((hausdorff(cand["param"], T) * PX, a))
        eP, eT = end_of(cand["param"]), end_of(T)
        if eP is not None and eT is not None and np.isfinite(eP).all():
            endbits = max(endbits, float(np.hypot(*(eP - eT))))
    def mx(v): return max(v) if v else (float("nan"), None)
    def at(v, alphas): 
        s = [d for d, a in v if any(abs(a - b) < 1e-12 for b in alphas)]
        return max(s) if s else float("nan")
    line = dict(name=name, full_points=sum(len(R) for R in F), runs=len(F),
                end_px={k: dict(worst=mx(v)[0], at=mx(v)[1], registered=at(v, REG), n=len(v)) for k, v in acc.items()},
                picture_px={k: dict(worst=mx([x for x in v if x[0] == x[0]])[0], at=mx([x for x in v if x[0] == x[0]])[1], registered=at(v, REG), nan=sum(1 for x in v if x[0] != x[0])) for k, v in hd.items()},
                proposal_vs_trunk_px=dict(worst=mx([x for x in pt if x[0] == x[0]])[0], at=mx([x for x in pt if x[0] == x[0]])[1], registered=at(pt, REG), nan=sum(1 for x in pt if x[0] != x[0])),
                proposal_vs_trunk_end_units=endbits)
    report.append(line)
    print(f"\n== {name}: full sampling {line['full_points']} points in {line['runs']} runs; tolerance {TOL * PX:.4f} px")
    print("  end of the visible part vs the release's end (px; ends inside the frame only): worst over k/240 | at | worst at registered")
    for k, v in line["end_px"].items():
        print(f"    {k:11s} {v['worst']:10.4f} | {v['at']} | {v['registered']:.4f}   (n={v['n']})")
    print("  whole visible curve vs the release's partial curve, Hausdorff inside |y|<=4.6 (px): worst | at | registered")
    for k, v in line["picture_px"].items():
        print(f"    {k:11s} {v['worst']:10.4f} | {v['at']} | {v['registered']:.4f}  (nan {v['nan']})")
    v = line["proposal_vs_trunk_px"]
    print(f"  parameter cut vs trunk's own frame (Hausdorff, px): worst {v['worst']:.5f} at {v['at']}; registered {v['registered']:.5f}; ends differ by at most {endbits:.3g} units")
json.dump(report, open(f"{HERE}/e2_analysis.json", "w"), default=float)
