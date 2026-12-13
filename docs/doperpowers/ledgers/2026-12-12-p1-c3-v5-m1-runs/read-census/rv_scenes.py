"""read_versions.py's six scenes as Scene classes, for reads3.py's self-check: the scene builders are taken from that
file unchanged; its harness (the frame rows and the reader records) is replaced by plain getters, which reads3.py's
hooks see like any updater's reads."""
import ast
import pathlib

from manim import *  # noqa: F401,F403
from manim import Scene

_HERE = pathlib.Path(__file__).resolve().parent
SRC = next(q for q in (_HERE / "read_versions.py", _HERE.parent / "read_versions.py") if q.exists()).read_text()
GET = {"x": lambda m: m.get_x(), "y": lambda m: m.get_y(), "opacity": lambda m: m.get_fill_opacity()}
W = {}


def original(name, m):
    m._rv_name = name
    return m


def watch(objects):
    W.clear()
    W.update(objects)


def reader(handle, reads, takes_dt=True):
    if takes_dt:
        def u(m, dt):
            for n, p in reads:
                GET[p](W[n])
    else:
        def u(m):
            for n, p in reads:
                GET[p](W[n])
    return u


def item(sc, kind, run_time, *anims, **kw):
    if kind == "wait":
        sc.wait(run_time, **kw)
    else:
        sc.play(*anims, run_time=run_time, **kw)


_fns = [n for n in ast.parse(SRC).body if isinstance(n, ast.FunctionDef) and n.name.startswith("v10_")]
exec(compile(ast.Module(body=_fns, type_ignores=[]), "read_versions.py", "exec"), globals())
for _i in range(1, 7):
    _f = globals()[f"v10_{_i}"]
    globals()[f"V10_{_i}"] = type(f"V10_{_i}", (Scene,), {"construct": (lambda self, f=_f: f(self)),
                                                         "__module__": __name__})
