"""V4's golden runner (C3 V4; contract Z5): runs each case's program on the pinned Manim
and records what `tests/parity/v4_record.py` defines. Runs under the pinned release's
venv, never in a test.

A case is `(name, steps)`, or `(name, steps, extra)` whose dict `extra` is copied into
its golden entry as it is. Its golden holds the steps, `results` (each `get` step's
value, in order) and `shapes` (the record of every named mobject at the end), or
`raises` (the class name of the exception Manim raised) and `raises_at` (the index of
the step that raised, found by running ever longer prefixes) when the program fails.

A recorded value is an array of numbers (`f64`), `{"rgb": ...}` (a colour's encoded
RGB), `{"none": true}`, `{"list": [...]}`, `{"shape": record}` (a mobject), a dict, a
string or a boolean.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from programs import run as run_program  # noqa: E402
from v4_record import record  # noqa: E402

LABELS: tuple = (manim.SingleStringMathTex, manim.Text, manim.MarkupText, manim.Paragraph)


def is_group(m) -> bool:
    return isinstance(m, (manim.VGroup, manim.Group))


def dashed(m):
    """A dashed path's dashes: Manim holds each as a submobject (its tips beside them)."""
    if not isinstance(m, (manim.DashedLine, manim.DashedVMobject)):
        return None
    pieces = [s for s in m.submobjects if not isinstance(s, manim.ArrowTip)]
    return [p.points for p in pieces], pieces, pieces[0] if pieces else m


def is_label(m) -> bool:
    return isinstance(m, LABELS)


class Namespace:
    """Manim's classes, `ClassRef(name)` and whatever a generator adds."""

    def __init__(self, **extra):
        self.extra = extra

    def __getattr__(self, name):
        if name == "ClassRef":
            return lambda n: getattr(self, n)
        if name in self.extra:
            return self.extra[name]
        return getattr(manim, name)


def encode(v):
    if v is None:
        return {"none": True}
    if isinstance(v, manim.ManimColor):
        return {"rgb": f64(v.to_rgb())}
    if isinstance(v, manim.Mobject):
        return {"shape": encode(record(v, is_group, is_label, dashed))}
    if isinstance(v, (bool, np.bool_)):
        return bool(v)
    if isinstance(v, str):
        return v
    if isinstance(v, dict):
        return {k: encode(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)) and (not v or not isinstance(v[0], (int, float, np.number))):
        return {"list": [encode(x) for x in v]}
    return f64(np.asarray(v, dtype=float))


def raises_at(steps: list, ns) -> tuple[int, str] | None:
    """The index of the first step whose prefix raises, and the exception's class name."""
    for i in range(len(steps)):
        try:
            run_program(steps[:i + 1], ns, manim.ManimColor, lambda step, v: None)
        except Exception as e:  # noqa: BLE001 -- recorded by class
            return i, type(e).__name__
    return None


def run_cases(name: str, cases: list, generator: str, namespace: Namespace | None = None) -> Path:
    ns = namespace or Namespace()
    out = []
    seen: set[str] = set()
    for case_name, steps, *extra in cases:
        extra = extra[0] if extra else {}
        assert case_name not in seen, case_name
        seen.add(case_name)
        results: list = []
        try:
            objs = run_program(steps, ns, manim.ManimColor, lambda step, v: results.append(encode(v)))
        except Exception as e:  # noqa: BLE001 -- the golden records which, and at which step
            at = raises_at(steps, ns)
            assert at is not None and at[1] == type(e).__name__, (case_name, at, e)
            out.append({"name": case_name, "steps": steps, "raises": type(e).__name__, "raises_at": at[0], **extra})
            continue
        shapes = {k: encode(record(o, is_group, is_label, dashed)) for k, o in objs.items() if isinstance(o, manim.Mobject)}
        out.append({"name": case_name, "steps": steps, "results": results, "shapes": shapes, **extra})
    return write(name, out, generator)


# Steps of a program (`programs.py`). A keyword dict whose one key is "color" reads as
# a colour there: a case that sets only the colour gives another keyword with it.
def new(name, cls, *args, **kwargs):
    return ["new", name, cls, *args, kwargs] if kwargs else ["new", name, cls, *args]


def get(name, method, args=None, kwargs=None):
    return ["get", name, method, args or [], kwargs or {}]


def do(name, method, args=None, kwargs=None):
    return ["do", name, method, args or [], kwargs or {}]


def let(new_name, name, method, args=None, kwargs=None):
    return ["let", new_name, name, method, args or [], kwargs or {}]


def built(cls, *args, reads=(), **kwargs):
    """A case's steps: the object `m` built, then each read (a name, or a tuple of
    name, args and kwargs)."""
    return [new("m", cls, *args, **kwargs), *(get("m", *r) if isinstance(r, tuple) else get("m", r) for r in reads)]
