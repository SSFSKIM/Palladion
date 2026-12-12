"""Part 1 (c3/frame-clock-p1) under Scene(frame_clock="manim"): whether a scene that is only wp:924's two-builder
Succession (Square(1.0); Succession(a.animate(run_time=0.3).shift(RIGHT), a.animate(run_time=0.3).shift(0.5 UP)))
takes the compile's `_f1_items` path (compile.py:328-330: `_f1_resolve`, `_f1_later_writers`), alone and with an
observer play appended (a 0.1 s play of another object). No Manim. Run from the repository's root, PYTHONPATH=python."""
import palladion as P
from palladion import timeline as TL
from palladion.timeline import compile as C

seen = {}
for name in ("_f1_resolve", "_f1_later_writers"):
    orig = getattr(C.Compiler, name)

    def spy(self, _orig=orig, _name=name):
        seen.setdefault("ran", []).append(_name)
        return _orig(self)
    setattr(C.Compiler, name, spy)
init = C.Compiler.__init__


def keep(self, *a, **kw):
    init(self, *a, **kw)
    seen["c"] = self


C.Compiler.__init__ = keep
for observer in (False, True):
    seen.clear()
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square(side_length=1.0, fill_opacity=0.5)
    z = P.Triangle().shift(3 * P.RIGHT)
    s.add(a, z)
    items = [P.Succession(a.animate(run_time=0.3).shift(P.RIGHT), a.animate(run_time=0.3).shift(0.5 * P.UP))]
    if observer:
        items.append(z.animate(run_time=0.1).shift(P.UP))
    s.timeline = TL.Sequential(*items)
    try:
        s.to_wire()
        out = "built"
    except Exception as e:  # noqa: BLE001
        out = f"refused: {type(e).__name__}: {e}"
    c = seen["c"]
    print(f"observer play appended: {observer}: {out}; _f1_items {[(type(x).__name__, C._line(x).rsplit("/", 1)[-1]) for x, _ in c._f1_items]}; "
          f"ran: {seen.get('ran', [])}")
