"""This build: the scenes of holder_ends.py (the release), as the compile at this checkout
sees them; their companion.

The scenes, Scene(fps=10) on the default clock, x = Dot at the origin, y = Dot at (-2, -1, 0),
the updater attached before the timeline, move = y.animate(run_time=2).shift(RIGHT); w, what
the updater writes, is x unless stated:
  (brief)        f = lambda m, dt: m.shift(RIGHT * dt) on x;
                 Sequential(Parallel(AnimationGroup(Wait(0.01), group=x), move), Wait(1))
  (brief-ii)     Sequential(AnimationGroup(Wait(0.01), group=x), move, Wait(1))
  (brief-1f)     Sequential(AnimationGroup(Wait(0.01), group=x, run_time=0.1), move, Wait(1))
  (handoff)      f as in (brief);
                 Sequential(Parallel(Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1)), move), Wait(1))
  (handoff-end)  the same with no Wait after the Parallel
  (live)         f = lambda m, dt: x.shift(RIGHT * dt) on x;
                 Sequential(Parallel(Indicate(x, run_time=1), move), Wait(1))
  (live-ii)      Sequential(Indicate(x, run_time=1), move, Wait(1))
  (live-follower) f = lambda m: x.next_to(y, UP) on x, the timeline of (live)
  (dropped)      x.other = w, a Dot at (0, -2, 0); f = lambda m, dt: m.other.shift(RIGHT * dt) on
                 x, the timeline of (live)
  (dropped-ii)   the same, the timeline of (live-ii)
  (overlap-brief) f as in (brief); Sequential(Parallel(AnimationGroup(Wait(0.01), group=x),
                 AnimationGroup(Wait(2), group=x)), Wait(1))
  (overlap-dropped) f as in (dropped);
                 Sequential(Parallel(Indicate(x, run_time=1), AnimationGroup(Wait(2), group=x)), Wait(1))
  (beside-succession) f as in (brief); Sequential(Parallel(AnimationGroup(Wait(2), group=x),
                 Succession(Indicate(x, run_time=1), Wait(1))), Wait(1))
  (beside-succession-dropped) f as in (dropped), the timeline of (beside-succession)
  (beside-succession-dropped-ii) f as in (dropped), the refusal's remedy as worded:
                 Sequential(Indicate(x, run_time=1), Parallel(AnimationGroup(Wait(2), group=x),
                 Succession(Wait(1))), Wait(1))
  (pinned-dropped) f as in (dropped); Sequential(Parallel(AnimationGroup(Wait(2), group=x),
                 Indicate(x, run_time=1).at(0.5)), Wait(1)): the tree does not order the pinned
                 play's ends against the hold's end, the solve's frames do (needs the solver)

Per case: the refusal it raises, or that it builds; where it builds, the plan's account of
w's write (the suspensions the clip is split around, the live plays whose clone's write is
dropped, the live plays on x), the gaps `_gaps` takes, the step clips `Node.step` writes,
every interval's solved frames, and w's and y's centre x per frame from `pld-ir evaluate`
(the evaluated translation plus the handle's offset between its centre and its translation at
the compile). Where the release's rows (holder_ends.out, beside this file) are found, each
built frame k is set against the release's frame at k / 10 s: "=" where both centres agree as
printed (four decimals), else the release's values, and a case ends with the frames that
differ.

What the .out shows, against the release:
- (brief) refused: no span holds x (the hold rounds to no frame), Manim holds it to 2.0 s.
- (brief-ii), the remedy for a hold of frames, builds; Manim's 0.01 s play takes a frame of its
  own, which the default clock gives it none, so every later release frame is one late here
  (y's too). Set against the release's frame k + 1, it matches frames 0-19, and from 20 is a
  frame ahead, Manim's zero step at the wait's entry (a named difference). So it is not the
  remedy offered for a hold of no frame.
- (brief-1f), the remedy offered for a hold of no frame (on its own, a run time of one frame),
  builds and matches frames 0-20; from frame 21 a frame ahead, Manim's zero step at the
  wait's entry (a named difference).
- (handoff) builds; frames 10-19 a frame behind (the release steps on the hand-off frame, this
  build from the next), level from frame 20 through Manim's zero step at the wait's entry.
- (handoff-end) builds; the same frames 10-19, and nothing levels them: the scene ends.
- (live) and (dropped) refused by the short-hold refusal; before it reached the live splits
  they built and differed from frame 11 on, resuming at Indicate's end (1 s) where Manim
  resumes at the play's end (2 s), the offset never recovering.
- (live-ii) and (dropped-ii), that refusal's remedy, build and match through frame 29; from
  frame 30 a frame ahead, Manim's zero step at the wait's entry (a named difference).
- (live-follower) builds; frames 11-19 follow from Indicate's end where Manim holds x to
  2.0 s, equal from there (the named difference of shorter_holder's case (d)).
- (beside-succession) and (beside-succession-dropped), new: the release moves w from 1.0 s,
  where the Succession's Indicate finishes and its one flag for x clears (R1, R5), though
  the group beside it holds x to 2 s. At 368147199 both built held to 2 s (a silent wrong
  frame); at e40fa4d18 both are refused: (beside-succession), whose write steps through
  Indicate, with its facts alone, (beside-succession-dropped) with the remedy, Indicate in a
  play of its own.
- (beside-succession-dropped-ii), new: that remedy as worded builds and matches every frame
  the release draws (frames that differ: none).
- (pinned-dropped) builds only with the solver (the tree cannot order the pinned play's ends
  against the hold's end; without one it is refused by name): w held to 2.0 s, its one clip
  from the AnimationGroup's end to the scene's end, and every frame the release draws
  matches (frames that differ: none). It is the shape the solved frames newly build: before
  b1541e0ec it reached the timing solve with a backwards piece and failed as infeasible.

The build-side rows (holder_ends_build.out) were run at e40fa4d18. From 211201794 the head
refuses every stateful write under a suspender of its carrier (the floor), so the cases that
build here with a stateful write are refused there; the release rows (holder_ends.out) stand
as the release's pictures, which the release's own spans will be held to.

Run on a Linux host from the checkout's root, under tools/env, with a pld-ir built:
PALLADION_PLD_IR=<pld-ir> tools/env python3 <this file> > holder_ends_build.out

holder_ends_build.out: rerun whole at e40fa4d18's tree on palladion-cpu with the checkout's
own build/release pld-ir, with the three beside-succession cases added. Since 368147199, which
keeps a stateful write under a holder only in the plain shapes, (handoff), (handoff-end) and
(pinned-dropped) are refused there (the lines above give what they drew before); every other
case prints as at b6948886f but for this file's line numbers. Before that, it was rerun whole
at b6948886f's tree (this script and holder_ends.py with
(pinned-dropped) added) on palladion-cpu with that checkout's own build/release pld-ir: every
earlier case prints as before except the line numbers of this file. Earlier,
holder_ends_build.out was run at the tree of the commit that files it (3a6e4ca8f, head 1
reconciled with the solve route with the short-hold refusal reaching live plays, plus the
remedy for a hold of no frame; branch v5-recon-scratch), before it was committed, on palladion-cpu, with that checkout's existing build/release
pld-ir (nothing built for the run). holder_ends_build_db6c3f952.out: the same, run at
db6c3f952, before the refusal reached the live splits (this script then had a shorter header,
so its line numbers differ), where (live) and (dropped) still build. (overlap-brief) and
(overlap-dropped), a short hold inside a two-second hold of x in the same play, were added
after both runs: the release holds w to 2.0 s in each (holder_ends.out), and their rows here
await the next run on palladion-cpu, as do the refusals' texts above, whose remedy for a hold
of no frame now reads "a run time of one frame".
"""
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
from palladion.timeline.composition import AnimationGroup, Succession
from palladion.timeline import compile as K

PLD_IR = os.environ.get("PALLADION_PLD_IR")
FPS = 10


def dot(key, at=(0.0, 0.0, 0.0)):
    d = Dot(at)
    d.node.key = key
    return d


TITLES = {
    "brief": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x) beside the move",
    "brief-ii": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x) in its own play",
    "brief-1f": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x, run_time=0.1) in its own play",
    "handoff": "stateful m.shift(RIGHT * dt), Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1))",
    "handoff-end": "stateful m.shift(RIGHT * dt), Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1)), "
                   "no wait after",
    "live": "captured stateful x.shift(RIGHT * dt), Indicate(x, run_time=1) beside the move",
    "live-ii": "captured stateful x.shift(RIGHT * dt), Indicate(x, run_time=1) in its own play",
    "live-follower": "captured follower x.next_to(y, UP), Indicate(x, run_time=1) beside the move",
    "dropped": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) beside the move",
    "dropped-ii": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) in its own play",
    "overlap-brief": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x) beside "
                     "AnimationGroup(Wait(2), group=x)",
    "overlap-dropped": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) beside "
                       "AnimationGroup(Wait(2), group=x)",
    "beside-succession": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(2), group=x) beside "
                         "Succession(Indicate(x, run_time=1), Wait(1))",
    "beside-succession-dropped": "argument write m.other.shift(RIGHT * dt), AnimationGroup(Wait(2), group=x) "
                                 "beside Succession(Indicate(x, run_time=1), Wait(1))",
    "beside-succession-dropped-ii": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) in its own "
                                    "play, then AnimationGroup(Wait(2), group=x) beside Succession(Wait(1))",
    "pinned-dropped": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1).at(0.5) inside "
                      "AnimationGroup(Wait(2), group=x)",
}


def make(case):
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    w, hs = x, [x, y]
    if "dropped" in case:
        w = dot("w", (0.0, -2.0, 0.0))
        x.other = w
        hs.append(w)
        x.add_updater(lambda m, dt: m.other.shift(C.RIGHT * dt))
    elif case == "live-follower":
        x.add_updater(lambda m: x.next_to(y, C.UP))
    elif case.startswith("live"):
        x.add_updater(lambda m, dt: x.shift(C.RIGHT * dt))
    else:
        x.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    s = Scene(fps=FPS)
    s.add(*hs)
    move = y.animate(run_time=2).shift(C.RIGHT)
    if case == "overlap-brief":
        s.timeline = Sequential(Parallel(AnimationGroup(Wait(0.01), group=x), AnimationGroup(Wait(2), group=x)),
                                Wait(1))
    elif case == "overlap-dropped":
        s.timeline = Sequential(Parallel(Indicate(x, run_time=1), AnimationGroup(Wait(2), group=x)), Wait(1))
    elif case == "beside-succession-dropped-ii":
        s.timeline = Sequential(Indicate(x, run_time=1), Parallel(AnimationGroup(Wait(2), group=x), Succession(Wait(1))),
                                Wait(1))
    elif case.startswith("beside-succession"):
        s.timeline = Sequential(Parallel(AnimationGroup(Wait(2), group=x), Succession(Indicate(x, run_time=1), Wait(1))),
                                Wait(1))
    elif case == "pinned-dropped":
        s.timeline = Sequential(Parallel(AnimationGroup(Wait(2), group=x), Indicate(x, run_time=1).at(0.5)),
                                Wait(1))
    elif case == "brief":
        s.timeline = Sequential(Parallel(AnimationGroup(Wait(0.01), group=x), move), Wait(1))
    elif case == "brief-ii":
        s.timeline = Sequential(AnimationGroup(Wait(0.01), group=x), move, Wait(1))
    elif case == "brief-1f":
        s.timeline = Sequential(AnimationGroup(Wait(0.01), group=x, run_time=0.1), move, Wait(1))
    elif case.startswith("handoff"):
        play = Parallel(Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1)), move)
        s.timeline = Sequential(play) if case == "handoff-end" else Sequential(play, Wait(1))
    elif case.endswith("-ii"):
        s.timeline = Sequential(Indicate(x, run_time=1), move, Wait(1))
    else:
        s.timeline = Sequential(Parallel(Indicate(x, run_time=1), move), Wait(1))
    off = {k: h.get_x() - float(h.node.base("translation")[0]) for k, h in (("w", w), ("y", y))}
    return s, off, w.node.key


def release_rows():
    """The release's rows per case from holder_ends.out beside this file: {case: {frame:
    (x, y)}}, empty where the file is not there."""
    out, case = {}, None
    path = Path(__file__).with_name("holder_ends.out")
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
    s, off, wkey = make(case)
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
                       f"live {[nm(g) for g, _ in pw.live]}; writers of its property "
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
    print(f"    centre minus translation at the compile: w {off['w']:.4f}, y {off['y']:.4f}")
    print(f"    every interval (label, solved start, end; frames): "
          f"{[(iv.get('label'), s_['start'], s_['end']) for iv, s_ in zip(ivs, solved)]}")
    ids = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}

    def num(v):
        return float(v) if isinstance(v, (int, float)) else float.fromhex(v)

    rel, differ = RELEASE.get(case), []
    for k, line in enumerate(ev.splitlines()):
        f = json.loads(line)["nodes"]
        xx, yx = (num(f[ids[node]]["properties"]["translation"][0]) + off[key]
                  for key, node in (("w", wkey), ("y", "y")))
        cmp = ""
        if rel is not None:
            r = rel.get(k)
            if r is None:
                cmp = "  (no release frame)"
            elif (f"{r[0]:.4f}", f"{r[1]:.4f}") == (f"{xx:.4f}", f"{yx:.4f}"):
                cmp = "  ="
            else:
                cmp = f"  release w.x {r[0]:.4f}  y.x {r[1]:.4f}"
                differ.append(k)
        print(f"    frame {k} (t {k / FPS:.1f}): w.x {xx:.4f}  y.x {yx:.4f}{cmp}")
    if rel is not None:
        print(f"    frames that differ from the release: {differ or 'none'}")


for case in sys.argv[1:] or list(TITLES):
    print(f"({case}) {TITLES[case]}:")
    build(case)
