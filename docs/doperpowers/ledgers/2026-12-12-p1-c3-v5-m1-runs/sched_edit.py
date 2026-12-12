"""Does head 1 refuse a schedule edit made inside a traced step? One scene per verb."""
import traceback
from palladion import Dot
from palladion.timeline import Scene, Sequential, Wait
from palladion.theme import constants as C
from palladion.animation import updaters

def other(m, dt):
    m.shift(C.UP * dt)

def make(verb):
    d = Dot((0, 0, 0)); d.node.key = "d"
    def step(m, dt):
        m.shift(C.RIGHT * dt)
        if verb == "add_updater": m.add_updater(other)
        elif verb == "remove_updater": m.remove_updater(step)
        elif verb == "clear_updaters": m.clear_updaters()
        elif verb == "suspend_updating": m.suspend_updating()
        elif verb == "resume_updating": m.resume_updating()
    d.add_updater(step)
    s = Scene(fps=10); s.add(d); s.timeline = Sequential(Wait(0.5))
    return s, d

for verb in ("none", "add_updater", "remove_updater", "clear_updaters", "suspend_updating", "resume_updating"):
    s, d = make(verb)
    before = len(d.__dict__.get("_updaters", []))
    try:
        w = s.to_wire()
        after = len(d.__dict__.get("_updaters", []))
        print(f"{verb}: BUILT, {len(w)} bytes; the real handle's record {before} -> {after} events:",
              [e[0].kind for e in d.__dict__.get('_updaters', [])])
    except Exception as e:
        after = len(d.__dict__.get("_updaters", []))
        print(f"{verb}: {type(e).__name__}: {str(e)[:300]}; record {before} -> {after}")
        tb = traceback.extract_tb(e.__traceback__); print("   first frames:", [(f.name, f.lineno) for f in tb[:8]]); print("   last frames:", [(f.filename.rsplit("/",2)[-1], f.name, f.lineno) for f in tb[-6:]])
