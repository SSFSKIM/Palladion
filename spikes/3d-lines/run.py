"""On an L4: python run.py pics|times CASE[,CASE] [FORM,...]   pictures into out/, times into rows.jsonl"""
import sys, os, struct, numpy as np; from common import *
FORMS = {  # defines, flags of the resolve
    "line": (dict(), 0), "line-i1": (dict(INSTANTS=1), 0), "line-i8": (dict(INSTANTS=8), 0), "line-light": (dict(), 1), "eight": (dict(PASSES=8, INSTANTS=1), 1), "one": (dict(PASSES=1, INSTANTS=1), 0)}
def main():
    what, names, forms = sys.argv[1], sys.argv[2].split(","), (sys.argv[3] if len(sys.argv) > 3 else "line,eight").split(","); ms = float(os.environ.get("MS", 1000)); c, have = [], set(); L = "lines3d.slang"; T = ROOT / "truth"; C = ROOT / "cases"
    for n in names:
        N, M, w, h, mx, my, _, _ = struct.unpack("<4I4f", open(C / f"{n}.form", "rb").read(32)); H = struct.unpack("<8i18f", open(C / f"{n}.case", "rb").read(104)); assert H[1:3] == (w, h); haze, hcol, bg = H[11], H[12:15], H[19:22]; npane = H[7]
        raw = open(C / f"{n}.form", "rb").read(); D = DATA; (D / f"{n}.pts").write_bytes(raw[32:32 + 72 * N]); (D / f"{n}.pcs").write_bytes(raw[32 + 72 * N:32 + 72 * N + 16 * M])
        px = w * h * 16; b = T / f"{n}.n"; b = b if b.exists() else T / f"{n}.n4"; (D / f"{n}.back").write_bytes(open(b, "rb").read()[px:2 * px]); (D / f"{n}.depth").write_bytes(open(T / f"{n}.n4", "rb").read()[2 * px:3 * px])
        p = np.frombuffer(open(C / f"{n}.case", "rb").read()[-36 * npane:] if npane else bytes(36), "<f4").reshape(-1, 9); q = np.zeros((len(p), 12), "<f4"); q[:, :4] = p[:, :4]; q[:, 4:8] = p[:, 4:8]; q[:, 8] = p[:, 8]; (D / f"{n}.panes").write_bytes(q.tobytes())
        c += [f"bufile {k} {D}/{n}.{f}" for k, f in (("P", "pts"), ("Q", "pcs"), ("B", "back"), ("Z", "depth"), ("G", "panes"))] + [f"buf S {24 * N}"]
        for s in ((1, 2) if what == "times" else (1,)):
            W, Hh = w * s, h * s; c += [f"img A rgba16f {W} {Hh}", f"img E rgba16f {W} {Hh}", f"img R rgba32f {W} {Hh}"]
            for f in forms:
                d, fl = FORMS[f]; pipe = "g" + "".join(f"{k}{v}" for k, v in sorted(d.items()))
                if pipe not in have: have.add(pipe); c.append(f"gfx {pipe} {spv(L, 'vertex', 'main_vs', **d)} {spv(L, 'fragment', 'main_fs', **d)} rgba16f,rgba16f {'add' if 'PASSES' in d else 'over'} -")
                if "res" not in have: have.add("res"); c.append(f"comp res {spv(L, 'compute', 'resolve')}")
                a = lambda t0, t1, to: f"@P @Q @B @Z @G i:{W} i:{Hh} i:{npane} i:{fl} f:{mx} f:{my} f:{s} f:{haze} f:{hcol[0]} f:{hcol[1]} f:{hcol[2]} {t0} {t1} {to} f:{bg[0]} f:{bg[1]} f:{bg[2]} i:{N} i:0 @S"
                have.add("sl") if "sl" in have else (have.add("sl"), c.append(f"comp sl {spv(L, 'compute', 'slide')}")); c += ["frame", f"run slide sl {groups(N, 64)} 1 1 {a('i:0', 'i:0', 'i:0')}", f"draw lines {pipe} {6 * M * d.get('PASSES', 1)} 1 A,E - clear {a('i:0', 'i:0', 'i:0')}", f"run resolve res {groups(W)} {groups(Hh)} 1 {a('~A', '~E', '#R')}", "end", f"time {n}:{f}:{Hh} {ms if what == 'times' else 0}"]
                if what == "pics": c.append(f"dump R {OUT}/{n}.{f}")
    go(c, "rows.jsonl" if what == "times" else None, "lines")
if __name__ == "__main__": main()
