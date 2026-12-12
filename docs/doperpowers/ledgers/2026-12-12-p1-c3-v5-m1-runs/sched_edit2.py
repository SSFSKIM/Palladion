"""Does head 1 refuse a schedule edit made inside a traced step? One scene per verb; no step names itself."""
import traceback
from palladion import Dot
from palladion.timeline import Scene, Sequential, Wait
from palladion.theme import constants as C

def other(m, dt):
    m.shift(C.UP * dt)

def s_none(m, dt): m.shift(C.RIGHT * dt)
def s_add(m, dt): m.shift(C.RIGHT * dt); m.add_updater(other)
def s_remove(m, dt): m.shift(C.RIGHT * dt); m.remove_updater(other)
def s_clear(m, dt): m.shift(C.RIGHT * dt); m.clear_updaters()
def s_suspend(m, dt): m.shift(C.RIGHT * dt); m.suspend_updating()
def s_resume(m, dt): m.shift(C.RIGHT * dt); m.resume_updating()

for step in (s_none, s_add, s_remove, s_clear, s_suspend, s_resume):
    d = Dot((0, 0, 0)); d.node.key = "d"
    if step is s_remove:
        d.add_updater(other)
    d.add_updater(step)
    s = Scene(fps=10); s.add(d); s.timeline = Sequential(Wait(0.5))
    kinds = lambda: [e[0].kind + ":" + getattr(e[0].fn, "__name__", "-") for e in d.__dict__.get("_updaters", [])]
    before = kinds()
    try:
        w = s.to_wire()
        print(f"{step.__name__}: BUILT, {len(w)} bytes; real handle's record {before} -> {kinds()}")
    except Exception as e:
        tb = traceback.extract_tb(e.__traceback__)
        print(f"{step.__name__}: {type(e).__name__}: {str(e)[:400]}; record {before} -> {kinds()}")
        print("   last frames:", [(f.filename.rsplit("/", 2)[-1], f.name, f.lineno) for f in tb[-4:]])
