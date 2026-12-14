"""This build: one play whose members have different lengths, with an updater on the shorter
member's object attached before the play, as the compile at this checkout sees it; the
companion of shorter_holder.py (the release).

The scene (x = Dot at the origin, y = Dot at (-2, -1, 0), Scene(fps=10), the default clock):
    x.add_updater(f)
    timeline = Sequential(Parallel(H, y.animate(run_time=2).shift(RIGHT)), Wait(1))
  (a) stateful:  f = lambda m, dt: m.shift(RIGHT * dt),  H = Indicate(x, run_time=1)
  (b) follower:  f = lambda m: m.next_to(y, UP),         H = Indicate(x, run_time=1)
  (c), (d): (a), (b) with H = AnimationGroup(Indicate(x, run_time=1)), a holder whose copies
  are frozen (a member of AnimationGroup), so the compile does suspend x's updater under it.
The two remedies the refusal of (c) may offer, each as worded, on (c)'s updater:
  (c-i)  the holder given its play's length (run_time equal to the play's):
         H = AnimationGroup(Indicate(x, run_time=1), run_time=2), the timeline as above;
  (c-ii) the holder in its own play:
         timeline = Sequential(AnimationGroup(Indicate(x, run_time=1)),
                               y.animate(run_time=2).shift(RIGHT), Wait(1))

Per case: the refusal it raises, or that it builds; where it builds, what the plan leaves
the emitter for x's write (the suspensions the clip is split around, the live plays whose
clone's write is dropped, the live plays on x), each read of `suspension_spans` and its
answer, the gaps `_gaps` takes, the compile's freeze clusters (`Compiler._gap`), the step
clips `Node.step` writes (with their solved frames), and x's and y's centre x per frame from
`pld-ir evaluate`. A centre x is the evaluated translation plus the handle's offset between
its centre and its translation at the compile (y's geometry sits at (-2, -1)). Where the
release's rows (shorter_holder.out, beside this file) are found, each built frame k is set
against the release's frame at k / 10 s: "=" where both centres agree as printed (four
decimals), else the release's values, and a case ends with the frames that differ.

What the .out shows, against the release: (a) refused (an animation beside an incremental
step); (b) builds, frame 0 the first-frame write and frames 1-19 the follower a frame ahead of
Manim's (its source moved by a later animation of the same play), both named differences;
(c) refused by the shorter-holder refusal, with its one remedy; (d) builds, frames 11-19 the
follower following from the group's end where Manim holds it to 2.0 s (a named difference),
equal from there; (c-i) builds and matches every frame; (c-ii), the remedy the refusal offers,
builds and matches through frame 29, and from frame 30 is a frame ahead, Manim's zero step at
the wait's entry (a named difference).

Run on a Linux host from the checkout's root, under tools/env, with a pld-ir built:
PALLADION_PLD_IR=<pld-ir> tools/env python3 <this file> > shorter_holder_build.out

shorter_holder_build.out: run at 74560e752 (head 1 reconciled with the solve route and this
refusal, branch v5-recon-scratch) on palladion-cpu, with that checkout's existing
build/release pld-ir (nothing built for the run)."""
import json
import os
import subprocess
import sys
import tempfile
import traceback
from pathlib import Path

from palladion import Dot, Indicate
from palladion.animation import updaters as U
from palladion.animation.updaters import UpdaterRefused
from palladion.core import nodes as N
from palladion.theme import constants as C
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline.composition import AnimationGroup
from palladion.timeline import compile as K

PLD_IR = os.environ.get("PALLADION_PLD_IR")
FPS = 10


def dot(key, at=(0.0, 0.0, 0.0)):
    d = Dot(at)
    d.node.key = key
    return d


TITLES = {
    "a": "stateful m.shift(RIGHT * dt), Indicate(x, run_time=1)",
    "b": "follower m.next_to(y, UP), Indicate(x, run_time=1)",
    "c": "stateful m.shift(RIGHT * dt), AnimationGroup(Indicate(x, run_time=1))",
    "d": "follower m.next_to(y, UP), AnimationGroup(Indicate(x, run_time=1))",
    "c-i": "stateful m.shift(RIGHT * dt), AnimationGroup(Indicate(x, run_time=1), run_time=2)",
    "c-ii": "stateful m.shift(RIGHT * dt), AnimationGroup(Indicate(x, run_time=1)) in its own play",
}


def make(case):
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    if case[0] in "ac":
        x.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    else:
        x.add_updater(lambda m: m.next_to(y, C.UP))
    s = Scene(fps=FPS)
    s.add(x, y)
    move = y.animate(run_time=2).shift(C.RIGHT)
    if case in "ab":
        s.timeline = Sequential(Parallel(Indicate(x, run_time=1), move), Wait(1))
    elif case in ("c", "d"):
        s.timeline = Sequential(Parallel(AnimationGroup(Indicate(x, run_time=1)), move), Wait(1))
    elif case == "c-i":
        s.timeline = Sequential(Parallel(AnimationGroup(Indicate(x, run_time=1), run_time=2), move), Wait(1))
    else:
        s.timeline = Sequential(AnimationGroup(Indicate(x, run_time=1)), move, Wait(1))
    off = {k: h.get_x() - float(h.node.base("translation")[0]) for k, h in (("x", x), ("y", y))}
    return s, off


def release_rows():
    """The release's rows per case from shorter_holder.out beside this file: {case: {frame:
    (x, y)}}, empty where the file is not there."""
    out, case = {}, None
    path = Path(__file__).with_name("shorter_holder.out")
    if not path.is_file():
        return out
    for line in path.read_text().splitlines():
        if line.startswith("("):
            case = line[1:line.index(")")]
            out[case] = {}
        elif line.strip().startswith("t ") and case is not None:
            t, rest = line.strip()[2:].split(":", 1)
            parts = rest.split()
            out[case][round(float(t) * FPS)] = (float(parts[1]), float(parts[3]))
    return out


RELEASE = release_rows()


def nm(item):
    return U._play(item) if item is not None else "?"


def pts(a, b):
    return f"({a!r} .. {b!r})"


def build(case):
    s, off = make(case)
    log = []
    real = dict(gap=K.Compiler._gap, step=N.Node.step, spans=U.suspension_spans, gaps=U._gaps, emit=U.emit)

    def gap(self, cluster):
        got = self._frames(need=False)
        out = real["gap"](self, cluster)
        log.append(f"Compiler._gap cluster {[nm(i) for i, _ in cluster]}: solve read {got is not None}; "
                   f"spans {[[nm(i) for i in items] for items, _ in out] or 'none'}")
        return out

    def step(self, prop, fn, **kw):
        log.append(f"Node.step: {getattr(self, 'key', None)}.{prop}")
        return real["step"](self, prop, fn, **kw)

    def spans(compiler, node, prop=None):
        out = real["spans"](compiler, node, prop)
        log.append(f"suspension_spans({getattr(node, 'key', node)}, {prop}): "
                   f"{[[nm(i) for i in items] for items, _ in out] or 'none'}")
        return out

    def gaps(compiler, clock, pw):
        out = real["gaps"](compiler, clock, pw)
        log.append(f"_gaps for {pw.write.prop} of {getattr(pw.write.node, 'key', '?')}: "
                   f"{[pts(a, b) for a, b, _ in out] or 'none'}")
        return out

    def emit(compiler, handles):
        plan = U._PLANS.get(compiler)
        for pw in (plan.planned if plan else []):
            log.append(f"planned: {getattr(pw.write.node, 'key', '?')}.{pw.write.prop} over {pts(pw.start, pw.end)}"
                       f" stateful {pw.stateful} incremental {pw.write.incremental}; splits "
                       f"{[nm(g) for g, _ in pw.splits]}, dropped {[nm(g) for g, _ in pw.dropped]}, "
                       f"live {[nm(g) for g, _ in pw.live]}; writers of x.translation "
                       f"{[nm(o) for o in compiler.writers(pw.write.node, pw.write.prop)]}")
        return real["emit"](compiler, handles)

    K.Compiler._gap, N.Node.step = gap, step
    U.suspension_spans, U._gaps, U.emit = spans, gaps, emit
    try:
        wire = s.to_wire()
    except Exception as x:
        print(f"  refused ({type(x).__name__}): {x}")
        tb = traceback.extract_tb(x.__traceback__)
        def where(f):
            return f.filename.rsplit("/palladion/", 1)[-1] if "/palladion/" in f.filename else Path(f.filename).name

        print("    raised through: " + " <- ".join(f"{where(f)}:{f.name}" for f in reversed(tb[-4:])))
        for line in log:
            print(f"    {line}")
        return
    finally:
        K.Compiler._gap, N.Node.step = real["gap"], real["step"]
        U.suspension_spans, U._gaps, U.emit = real["spans"], real["gaps"], real["emit"]
    print("  builds")
    for line in log:
        print(f"    {line}")
    if not PLD_IR:
        print("    (no PALLADION_PLD_IR: not evaluated)")
        return
    with tempfile.TemporaryDirectory() as d:
        w, p = Path(d) / "s.wire", Path(d) / "s.pldn"
        w.write_bytes(wire)
        r = subprocess.run([PLD_IR, "build", str(w), "-o", str(p)], capture_output=True, text=True)
        if r.returncode:
            print(f"    pld-ir build failed: {r.stderr.strip()}")
            return
        dump = json.loads(subprocess.run([PLD_IR, "dump", str(p)], capture_output=True, text=True, check=True).stdout)
        ev = subprocess.run([PLD_IR, "evaluate", str(p)], capture_output=True, text=True, check=True).stdout
    ivs, solved = dump["composition"]["timing"]["intervals"], dump["baked"]["solved"]
    print(f"    centre minus translation at the compile: x {off['x']:.4f}, y {off['y']:.4f}")
    print(f"    every interval (label, solved start, end; frames): "
          f"{[(iv.get('label'), s_['start'], s_['end']) for iv, s_ in zip(ivs, solved)]}")
    ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}

    def num(v):
        return float(v) if isinstance(v, (int, float)) else float.fromhex(v)

    rel, differ = RELEASE.get(case), []
    for k, line in enumerate(ev.splitlines()):
        f = json.loads(line)["nodes"]
        xx, yx = (num(f[ids[key]]["properties"]["translation"][0]) + off[key] for key in ("x", "y"))
        cmp = ""
        if rel is not None:
            r = rel.get(k)
            if r is None:
                cmp = "  (no release frame)"
            elif (f"{r[0]:.4f}", f"{r[1]:.4f}") == (f"{xx:.4f}", f"{yx:.4f}"):
                cmp = "  ="
            else:
                cmp = f"  release x.x {r[0]:.4f}  y.x {r[1]:.4f}"
                differ.append(k)
        print(f"    frame {k} (t {k / FPS:.1f}): x.x {xx:.4f}  y.x {yx:.4f}{cmp}")
    if rel is not None:
        print(f"    frames that differ from the release: {differ or 'none'}")


for case in sys.argv[1:] or list(TITLES):
    print(f"({case}) {TITLES[case]}:")
    build(case)
