"""Compile cost at C, per recorded case on the solved route, as the runner compiles
(`_to_wire(arm, for_build=True)`): the default (the model's arm) against TREE_ONLY (the model
never run); the time in solver asks; whether the compile read the build's solve without an
order asking it (count_solves' class). Best of R runs each. One core.
Run from a checkout's root under tools/env: python3 cost_compile.py OUT.json [R]"""
import json, sys, time
from palladion.timeline import compile as C
from palladion.timeline.listpresence import TREE_ONLY
from palladion.timeline.tests import listdiff as LD

R = int(sys.argv[2]) if len(sys.argv) > 2 else 3
asks = []
real_ask = C.Compiler._ask_solver
def ask(self, wire):
    t = time.perf_counter()
    try:
        return real_ask(self, wire)
    finally:
        asks.append(time.perf_counter() - t)
C.Compiler._ask_solver = ask
seen = {}
real_check = C.Compiler.check_solve
def check(self, wire):
    seen["read"] = self.__dict__.get("_solved") is not None
    seen["step3"] = self.model_frames() is not None
    return real_check(self, wire)
C.Compiler.check_solve = check

def timed(case, arm):
    best, best_ask = None, None
    for _ in range(R):
        asks.clear(); seen.clear()
        scene = LD.scene_of(case)
        t = time.perf_counter()
        scene._to_wire(arm, for_build=True)
        dt = time.perf_counter() - t
        if best is None or dt < best:
            best, best_ask = dt, sum(asks)
    return best, best_ask, dict(seen)

out = {}
for n, case in LD.cases().items():
    try:
        m, m_ask, s = timed(case, None)
        t, t_ask, _ = timed(case, TREE_ONLY)
    except Exception as e:  # noqa: BLE001
        out[n] = {"refused": type(e).__name__}
        continue
    cls = "step3" if s.get("step3") else ("solve read without an order" if s.get("read") else "no solve")
    out[n] = {"model": m, "model_ask": m_ask, "tree_only": t, "tree_only_ask": t_ask, "class": cls}
json.dump(out, open(sys.argv[1], "w"), indent=1)
built = {k: v for k, v in out.items() if "model" in v}
M, T = sum(v["model"] for v in built.values()), sum(v["tree_only"] for v in built.values())
print(f"built {len(built)}; model {M:.2f}s tree_only {T:.2f}s; model share {(M - T) / M:.1%}")
