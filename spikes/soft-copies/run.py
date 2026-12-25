"""On an L4: python run.py pics|times CASE[,CASE] [FORM,...]   pictures into out/, times into rows.jsonl. A form is s (sharp) or b (blurred), then kN slices, gN parts, jN poses, x NAME VALUE defines: b-k4-g1-j3"""
import sys, os, struct, numpy as np; from common import *
HEAD = "<8i8f"
def load(n):
    raw = np.memmap(ROOT / "cases" / f"{n}.case", np.uint8, "r"); h = struct.unpack(HEAD, raw[:64].tobytes()); magic, W, H, K, N, ns, np_, side = h[:8]; assert magic == 0x50F7; at = 64
    def take(*s): nonlocal at; k = int(np.prod(s)); a = np.frombuffer(raw[at:at + 4 * k].tobytes(), "<f4").reshape(s); at += 4 * k; return a
    keys = take(K, N, 12); own = take(N, 4); sk = take(K, ns, 12); take(ns, 8); pics = take(np_, side, side, 4); mid = take(2, 3, 4); assert at == len(raw), f"{n}.case: {len(raw)} bytes, {at} expected"; P = np.stack(np.meshgrid(np.linspace(-.5, .5, 9) * W / h[8], np.linspace(-.5, .5, 9) * H / h[8]), -1).reshape(-1, 2); near = 2.; run = max(float(np.abs((lambda q: q[:, :2] / q[:, 2:] * h[8])(np.c_[P * z, np.full(81, z), np.ones(81)] @ mid[e].T) - P * h[8]).max()) for e in (0, 1) for z in (near, 1e4))
    return dict(W=W, H=H, K=K, N=N, f=h[8], cx=h[9], cy=h[10], bg=h[11:14], keys=keys, own=own, pics=pics, mid=mid, side=side, run=run)
def srgb8(p): rgb = np.where(p[..., :3] <= .0031308, 12.92 * p[..., :3], 1.055 * np.maximum(p[..., :3], 1e-9) ** (1 / 2.4) - .055); return (np.clip(np.concatenate([rgb, p[..., 3:]], -1), 0, 1) * 255 + .5).astype(np.uint8)
def mips(p):
    out = [srgb8(p).tobytes()]
    while p.shape[1] > 1: p = .25 * (p[:, 0::2, 0::2] + p[:, 1::2, 0::2] + p[:, 0::2, 1::2] + p[:, 1::2, 1::2]); out.append(srgb8(p).tobytes())
    return b"".join(out)
def form(f):
    o = dict(blur=f[0] == "b", k=1, g=1, j=3, core=0, u=0, d={}); 
    for x in f.split("-")[1:]:
        if x[0] in "kgju" and x[1:].isdigit(): o[x[0]] = int(x[1:])
        elif x == "core": o["core"] = 1
        elif x[0] == "x": k, v = x[1:].split("="); o["d"][k] = v
    return o
def main():
    what, names, forms = sys.argv[1], sys.argv[2].split(","), sys.argv[3].split(","); ms = float(os.environ.get("MS", 1000)); c, have = [], set(); L = "soft.slang"
    for n in names:
        s = load(n); W, H, N = s["W"], s["H"], s["N"]; D = DATA; px = W * H * 16; (D / f"{n}.own").write_bytes(s["own"].tobytes()); (D / f"{n}.pics").write_bytes(mips(s["pics"])); (D / f"{n}.mid").write_bytes(s["mid"].tobytes())
        z = s["keys"][s["K"] // 2][:, [2, 5, 8]] @ np.array([.5, .5, 1]); (D / f"{n}.order").write_bytes(np.argsort(-z, kind="stable").astype("<u4").tobytes()); (D / f"{n}.front").write_bytes(np.argsort(z, kind="stable").astype("<u4").tobytes())
        q = s["keys"][:, :, None, 6:9] + s["keys"][:, :, None, 0:3] * np.array([0, 1, 0, 1])[:, None] + s["keys"][:, :, None, 3:6] * np.array([0, 0, 1, 1])[:, None]; assert q[..., 2].min() > .03 and np.isfinite(s["keys"]).all(); x = np.clip(q[..., 0] / q[..., 2] * s["f"] + s["cx"], 0, W); y = np.clip(q[..., 1] / q[..., 2] * s["f"] + s["cy"], 0, H); screens = ((np.ptp(x, (0, 2)) + 2) * (np.ptp(y, (0, 2)) + 2)).sum() / W / H; fr = np.argsort(z, kind="stable"); s["fill"] = np.cumsum(((np.ptp(x, (0, 2)) + 2) * (np.ptp(y, (0, 2)) + 2))[fr]); s["fill"] /= s["fill"][-1]; assert screens < 400, f"{n}: {screens:.0f} screens of quads"
        c += [f"bufile {k} {D}/{n}.{f}" for k, f in (("O", "own"), ("R", "order"), ("F", "front"), ("M", "mid"))] + [f"arrm P rgba8srgb {s['side']} {s['side']} {len(s['pics'])} {D}/{n}.pics"]
        for f in forms:
            o = form(f); J = np.linspace(0, s["K"] - 1, o["j"]).round().astype(int); kf = D / f"{n}.keys{o['j']}"; kf.write_bytes(np.ascontiguousarray(s["keys"][J].transpose(1, 0, 2)).tobytes()); c.append(f"bufile K {kf}")
            tr = ROOT / "truth" / f"{n}.{'n' if o['blur'] else 'ns'}"; raw = np.fromfile(tr, np.uint8, 3 * px) if o["blur"] else np.fromfile(tr, np.uint8, 3 * px); (D / f"{n}.back").write_bytes(raw[px:2 * px].tobytes()); (D / f"{n}.depth").write_bytes(np.fromfile(ROOT / "truth" / f"{n}.n4", np.uint8, px, offset=2 * px).tobytes()); c += [f"bufile B {D}/{n}.back", f"bufile Z {D}/{n}.depth"]
            K = o["k"]; d = {**o["d"], "PARTS": o["g"], "STILL": 0 if o["blur"] else 1}; key = "".join(f"{k}{v}" for k, v in sorted(d.items())); c += [f"img A{k} rgba16f {W} {H}" for k in range(K)] + [f"img R rgba32f {W} {H}"] + ([f"img A1 r16f {W} {H}"] if 'AREA' in d else []) + [f"img {x}{k} {y} {W} {H}" for k in range(K * max(o["core"], min(o["u"], 1))) for x, y in (("Z", "d32"), ("Y", "r8"))]
            two = 'AREA' in d; fm = 'rgba16f,r16f' if two else 'rgba16f'; vs, fs = spv(L, 'vertex', 'main_vs', **d), spv(L, 'fragment', 'main_fs', **d)
            if "g" + key not in have: have.add("g" + key); c.append(f"gfx g{key} {vs} {fs} {fm} over -")
            if o["core"] and "c" + key not in have: have.add("c" + key); c += [f"gfx c{key} {vs} {spv(L, 'fragment', 'weigh_fs', **d)} r8 none greater", f"gfx t{key} {vs} {fs} {fm} over test", f"gfx b{key} {vs} {fs if two else spv(L, 'fragment', 'behind_fs', **d)} {fm} over behind"]
            if "nf" not in have: have.add("nf"); c += [f"comp nf {spv(L, 'compute', 'nearfar')}", f"comp wide {spv(L, 'compute', 'wider')}"]
            hw, hh = groups(W), groups(H); c += [f"img H0 rg32f {hw} {hh}", f"img H1 rg32f {hw} {hh}"]; reach = 1 if not o["blur"] else 1 + int(np.ceil(s["run"] / 8))
            if "lay" not in have: have.add("lay"); c.append(f"comp lay {spv(L, 'compute', 'lay')}")
            a = lambda k, co="H0", ct="H1", fl=0, order="R": f"@K @O @{order} @B @Z @M i:{W} i:{H} i:{o['j']} i:{k} i:{K} ~P f:{s['cx']} f:{s['cy']} f:{s['f']} i:{fl | (2 if two else 0) | (8 if o['u'] else 0)} " + " ".join(f"f:{x}" for x in s["bg"]) + f" #R i:{N} ~{co} #{ct} " + (f"~Y{k}" if o["core"] else "i:0") + f" i:{reach} f:{1 / s['side']} " + " ".join(f"~A{j}" for j in range(K)) + (" ~A1" if two else "")
            at = lambda k: "A0,A1" if two else f"A{k}"; nb = lambda k: ["nobar"] if k else []
            c += ["frame", f"run nearfar nf {groups(hw)} {groups(hh)} 1 {a(0, 'H1', 'H0')}", f"run widerx wide {groups(hw)} {groups(hh)} 1 {a(0, 'H0', 'H1', 4)}", f"run widery wide {groups(hw)} {groups(hh)} 1 {a(0, 'H1', 'H0')}"]
            for k in range(K * o["core"]): c += nb(k) + [f"draw weigh{k} c{key} {6 * N} 1 Y{k} Z{k} clear {a(k, order='F')}"]
            for k in range(K * o["core"]): c += nb(k) + [f"draw behind{k} b{key} {6 * N} 1 {at(k)} Z{k} clearc {a(k)}"]
            if o["u"]:      # from the front, in so many batches of the same area
                if "u" + key not in have: have.add("u" + key); c.insert(0, f"gfx u{key} {vs} {fs} {fm} under test"); 
                if "full" not in have: have.add("full"); c.insert(0, f"gfx full {spv(L, 'vertex', 'full_vs')} {spv(L, 'fragment', 'full_fs')} - none full")
                for k in range(K):
                    cut = np.searchsorted(s["fill"], np.linspace(0, 1, o["u"] + 1)); cut[0], cut[-1] = 0, N
                    for b in range(o["u"]): c += ([f"draw full{k}.{b} full 3 1 - Z{k} load {a(0).replace(f'~A0', f'~A{k}')}"] if b else []) + [f"draw u{k}.{b} u{key}+{6 * cut[b]} {6 * (cut[b + 1] - cut[b])} 1 A{k} Z{k} {'load' if b else 'clear1' if o['core'] else 'clear1z'} {a(k, order='F')}"]
            else:
             for k in range(K): c += nb(k) + ([f"draw front{k} t{key} {6 * N} 1 {at(k)} Z{k} load {a(k)}"] if o["core"] else [f"draw quads{k} g{key} {6 * N} 1 {at(k)} - clear {a(k)}"])
            c += [f"run lay lay {groups(W)} {groups(H)} 1 {a(0)}", "end", f"time {n}:{f} {ms if what == 'times' else 0}"]
            if what == "pics": c.append(f"dump R {OUT}/{n}.{f}"); os.environ.get("DUMPA") and c.append(f"dump A0 {OUT}/{n}.{f}.A0")
    go(c, "rows.jsonl" if what == "times" else None, "soft")
if __name__ == "__main__": main()
