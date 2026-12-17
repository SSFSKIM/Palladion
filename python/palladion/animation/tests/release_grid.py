"""Head 1 against the release-parity grid (C3 V10's goldens, `tests/parity/release_parity.py`): every case either
refuses by name or builds and draws what the pinned release draws, frame for frame. The full grid runs in the
c3-sdk job (`tests/parity/test_release_parity_grid.py`), a fixed sample in unit
(`test_release_parity_sample.py`); this module holds what both run.

The grid lands as its own pull request ahead of head 1. Until it does, `grid()` finds the reader at
`tests/parity/release_parity.py`, else in the directory `PALLADION_RELEASE_PARITY` names (a copy of
`tests/parity/release_parity.py` beside its `goldens/`), and is None where neither is there (the tests skip, saying
so).

**A case** is the grid's source text (`form(case)`), built with the SDK's classes of the same names over the case's
objects, the updater attached to x before the timeline (`step`, `argument` or `stroke`, as the generator's docstring
defines them). It refuses, or it builds, and then the package is evaluated frame by frame and set against the
release's rows (`rows(case)`).

**The alignment** (`compare`), from the release's own record of every updater call (`Row.calls`, each with its
source and its dt), never from the values:

- Values are compared within `TOL` (1e-9): Manim's centre is its points' bounding box, the build's a translation plus
  a fixed offset, so the two round apart by ulps; a step is 0.1 at the grid's 10 fps.
- y's centre x, which no updater writes, is compared at the same frame k on both sides.
- A release frame *steps* where one of its calls has a dt that is not 0, on x or on a play's copy (a live play's
  copies run the updater and the play carries their step into what it animates; V10's `Row.stepped` counts calls on
  x alone, so it is not used here). A build frame j steps where an updater interval of the package holds it, from
  the frame after the interval's start through its end.
- Release frame k is compared with the build frame j = k - o, where o is the offset so far. o rises by one,
  and only, at a release frame that takes no step where the build frame it meets does, while one of its calls is a
  dt-0 call from a wait's entry (W) or a play's first update (P) (`Row.zero_step`): Manim's zero step there replaces
  the frame's step, so the release falls a frame behind (the named difference at a wait's entry; head 2 restores it
  under `frame_clock="manim"`). Any other frame where one side steps and the other does not fails the case.
- A release frame that takes no step leaves the written value as it was: the value is checked equal to the frame
  before's, so the calls the build does not make (a play's first update beside a step, the after-loop update, a
  finish's resume) are shown to change nothing rather than assumed to.
- The build frames left unmatched are exactly the trailing ones: the scene's end frame, which the release does not
  draw, and one per rise of o.

The grid's zero-only frames (no call with a dt that is not 0), by their calls' sources, and what each does here:
A,P,R,W (2,388 frames) and A,P,W (272): a play's end into the scene's closing wait or the next play, whose W or P
zero call replaces the frame's step where the build steps there: a rise, at most one; A,P,R (24) and A,P (8): the
boundary between two plays, P beside the after-loop update: a rise where the build steps there, at most one; P only
(164): frame 0, on a free x, where neither side steps: matched, no rise; A,R (48) and A only (16): a boundary where
neither side steps (`H ; H` back to back): matched, no rise, and a step of the build there fails the case.
"""

from __future__ import annotations

import importlib.util
import json
import os
import subprocess
import tempfile
import traceback
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]


def grid():
    """The grid's reader module, or None where it is not there."""
    for d in (ROOT / "tests" / "parity", os.environ.get("PALLADION_RELEASE_PARITY")):
        if d and (Path(d) / "release_parity.py").is_file() and (Path(d) / "goldens").is_dir():
            spec = importlib.util.spec_from_file_location("release_parity", Path(d) / "release_parity.py")
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            return mod
    return None


def build_scene(rp, case):
    from palladion import Dot, FadeIn, FadeOut, Indicate, VGroup
    from palladion.theme import constants as C
    from palladion.timeline import Parallel, Scene, Sequential, Wait
    from palladion.timeline.composition import AnimationGroup, LaggedStart, LaggedStartMap, Succession

    at = {"x": (0.0, 0.0, 0.0), "y": (-2.0, -1.0, 0.0), "z": (1.0, 1.0, 0.0), "w": (0.0, -2.0, 0.0)}
    objs = {}
    for o in case["objects"]:
        objs[o] = Dot(at[o])
        objs[o].node.key = o
    x = objs["x"]
    if case["write"] == "argument":
        x.other = objs["w"]

        def _argument(m, dt):
            m.other.shift(C.RIGHT * dt)
        x.add_updater(_argument)
    elif case["write"] == "step":
        def _step(m, dt):
            m.shift(C.RIGHT * dt)
        x.add_updater(_step)
    else:
        def _stroke(m, dt):
            m.set_stroke(width=m.get_stroke_width() + dt)
        x.add_updater(_stroke)
    s = Scene(fps=case["fps"])
    s.add(*(objs[o] for o in case["add"]))
    env = {"AnimationGroup": AnimationGroup, "Succession": Succession, "LaggedStart": LaggedStart,
           "LaggedStartMap": LaggedStartMap, "Wait": Wait, "Indicate": Indicate, "FadeIn": FadeIn, "FadeOut": FadeOut,
           "VGroup": VGroup,
           "RIGHT": C.RIGHT, "UP": C.UP, "Sequential": Sequential, "Parallel": Parallel, **objs}
    s.timeline = eval(rp.form(case), {"__builtins__": {}}, env)  # noqa: S307  the grid's own text
    return s, objs


def _where(e):
    tb = traceback.extract_tb(e.__traceback__)
    inside = [f for f in tb if "/palladion/" in f.filename and "/tests/" not in f.filename]
    return (inside or tb)[-1].name if (inside or tb) else "?"


def evaluate(pld_ir, wire, tmp, verification=None):
    """The package's frames (each node's evaluated properties by key) and the frames its updater intervals step.
    With `verification`, the record of the compile that gave `wire` (`bake.compiled`): the package is accepted as a
    build accepts one (`bake.accept`, which checks every value a bake served its steps) before it is read."""
    w, p = Path(tmp) / "s.wire", Path(tmp) / "s.pldn"
    w.write_bytes(wire)
    r = subprocess.run([pld_ir, "build", str(w), "-o", str(p)], capture_output=True, text=True)
    if r.returncode:
        try:
            code = json.loads(r.stderr.strip().splitlines()[0])["code"]
        except (ValueError, KeyError, IndexError):
            raise RuntimeError(f"pld-ir build: {r.stderr.strip()}") from None
        raise Engine(code)
    if verification is not None:
        from palladion.animation import bake

        bake.accept(verification, p)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(p)], capture_output=True, text=True, check=True).stdout)
    ev = subprocess.run([pld_ir, "evaluate", str(p)], capture_output=True, text=True, check=True).stdout
    ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}
    ivs, solved = dump["composition"]["timing"]["intervals"], dump["baked"]["solved"]
    held = [(s["start"], s["end"]) for iv, s in zip(ivs, solved, strict=True) if iv.get("label") == "updater"]
    frames = [json.loads(line)["nodes"] for line in ev.splitlines()]
    return frames, ids, held


class Engine(Exception):
    """The engine refused the package by name (`pld-ir build`'s diagnostic code)."""

    def __init__(self, code):
        super().__init__(code)
        self.code = code


def _num(v):
    return float(v) if isinstance(v, (int, float)) else float.fromhex(v)


def run(rp, case, pld_ir, baked: bool = False, *, frame_clock="exact"):
    """('match', the largest gap within TOL) | ('admission', "clause N") | ('refused',
    reason) | ('differs', text) | ('error', text). With `baked`, a scene the Python stepped
    bake takes is built as a bake scene is, from two compiles (`bake.record`, then
    `bake.provide`), and a refusal of the bake's by its code is a refusal by name. On the Manim
    clock compare each sample at its own frame, without the exact clock's alignment."""
    from palladion.animation import bake
    from palladion.animation.updaters import Inadmissible, UpdaterRefused
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject import STROKE_WIDTH_UNIT

    try:
        s, objs = build_scene(rp, case)
        s.frame_clock = frame_clock
        off = {k: h.get_x() - float(h.node.base("translation")[0]) for k, h in objs.items()}
        if baked:
            bake.provide(s, bake.record(s))
        wire, verification = bake.compiled(s)
    except Inadmissible as e:
        return "admission", f"clause {e.clause}"
    except UpdaterRefused as e:
        return "refused", f"UpdaterRefused at {_where(e)}"
    except DiagnosticError as e:
        if not baked:
            if e.code == "BAKE_NEEDS_RUNNER" and isinstance(e.__cause__, Inadmissible):  # a scene head 1's
                return "admission", f"clause {e.__cause__.clause}"  # admission refuses: counted as head 1 did
            return "error", f"DiagnosticError at {_where(e)}: {e}"
        return "refused", f"{e.code} at {_where(e)}"
    except (NotImplementedError, ValueError) as e:  # the compiler's named refusals (a ValueError at its check)
        return "refused", f"{type(e).__name__} at {_where(e)}"
    except Exception as e:  # noqa: BLE001  any other exception is not a refusal
        return "error", f"{type(e).__name__} at {_where(e)}: {e}"
    with tempfile.TemporaryDirectory() as tmp:
        try:
            frames, ids, held = evaluate(pld_ir, wire, tmp, verification)
        except Engine as e:
            return "refused", f"the engine's {e.code}"
        except Exception as e:  # noqa: BLE001
            return "error", f"evaluate: {e}"
    written = {"argument": "w"}.get(case["write"], "x")

    def value(j):
        props = frames[j][ids[written]]["properties"]
        if case["write"] == "stroke":
            return _num(props["stroke_width"][0]) / STROKE_WIDTH_UNIT
        return _num(props["translation"][0]) + off[written]

    def y_x(j):
        return _num(frames[j][ids["y"]]["properties"]["translation"][0]) + off["y"]

    if frame_clock == "manim":
        return _same_index(rp.rows(case), [value(j) for j in range(len(frames))],
                           [y_x(j) for j in range(len(frames))])
    bstep = [any(a < j <= b for a, b in held) for j in range(len(frames))]
    bad, gap = compare(rp.rows(case), [value(j) for j in range(len(frames))], [y_x(j) for j in range(len(frames))],
                       bstep)
    return ("differs", bad) if bad else ("match", gap)


TOL = 1e-9  # golden.TOL: the two sides sum the same steps in a different order (the release's centre from its points'
# bounding box, the build's a translation plus a fixed offset; the stroke's width in the engine's units), so they
# round apart by ulps, 8.9e-16 at most over the grid (the c3-sdk test prints it); a step is 0.1 at the grid's 10 fps


def _same_index(rel, value, y_x):
    """For an explicitly pinned scene whose bake runs the release loop.

    With a 1.5 s FadeIn at 10 fps, frame 15 has resume, after-loop,
    wait-entry and first-frame calls, all dt=0. The baked samples already
    include them. Shifting the build back at that wait, as for a tracer
    that instead advances there, compares frame 16 to frame 15. Only
    the package endpoint is extra; compare both properties at k itself.
    """
    if len(value) != len(rel) + 1 or len(y_x) != len(value):
        return "differs", f"{len(rel)} drawn frames, {len(value)} build frames including endpoint"
    gap = 0.
    for k, row in enumerate(rel):
        for prop, want, got in (("written value", row.value, value[k]), ("y.x", row.y_x, y_x[k])):
            if not abs(got - want) <= TOL:
                return "differs", f"frame {k}: {prop} {got!r}, the release's {want!r}"
            gap = max(gap, abs(got - want))
    return "match", gap


def compare(rel, value, y_x, bstep):
    """(the first difference by the alignment above as text, or None where the two agree; the largest gap within
    `TOL` met on the way)."""
    gap = [0.0]

    def near(a, b):
        d = abs(a - b)
        if d <= TOL:
            gap[0] = max(gap[0], d)
            return True
        return False

    bad = _align(rel, value, y_x, bstep, near)
    return bad, gap[0]


def _align(rel, value, y_x, bstep, near):
    o = 0
    for k, r in enumerate(rel):
        rstep = any(c.dt != 0 for c in r.calls)
        j = k - o
        if j < 0 or j >= len(value):
            return f"frame {k}: no build frame {j}"
        if rstep != bstep[j]:
            if not rstep and bstep[j] and r.zero_step:
                o += 1
                j = k - o
            else:
                return (f"frame {k}: the release {'steps' if rstep else 'takes no step'} "
                        f"({' '.join(c.source + format(c.dt, 'g') for c in r.calls) or 'no call'}), the build's frame "
                        f"{j} {'steps' if bstep[j] else 'takes no step'}")
        if not rstep and k and not near(r.value, rel[k - 1].value):
            return f"frame {k}: the release's value moves ({rel[k - 1].value!r} to {r.value!r}) on dt-0 calls"
        if not near(r.value, value[j]):
            return f"frame {k}: written value {value[j]!r} at build frame {j}, the release's {r.value!r}"
        if not near(r.y_x, y_x[k]):
            return f"frame {k}: y.x {y_x[k]!r}, the release's {r.y_x!r}"
    left = len(value) - (len(rel) - o)
    if left != 1 + o:
        return f"{left} build frames left unmatched after the release's {len(rel)}, not 1 + {o}"
    return None
