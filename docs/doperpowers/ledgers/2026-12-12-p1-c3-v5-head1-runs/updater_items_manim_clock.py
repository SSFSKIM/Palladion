"""This build: the updater items (AddUpdater, RemoveUpdater, ClearUpdaters) as part 1's
exported-class ratchet reads them (test_frame_clock.py:
test_every_exported_animation_writes_exactly_what_its_class_declares), and an updater under
Scene(frame_clock="manim").

1. Per item, on the ratchet's four objects: the families `Compiler._footprint` gives it
   (what the ratchet compares against `_RECEIVERS`), alone and in the ratchet's build,
   `Sequential(x)` under frame_clock="manim", with what that build raises.
2. Under frame_clock="manim": a Dot with an updater attached by a call, and one attached by an
   AddUpdater item; whether each builds, the step clips written, and with a pld-ir, the
   Dot's x per frame (the release's, with its zero steps, is 0.4 a frame from the first
   frame after the play's first).

Run on a Linux host from the checkout's root, under tools/env:
PALLADION_PLD_IR=<pld-ir> tools/env python3 <this file> > updater_items_manim_clock.out

updater_items_manim_clock.out: run at 9493ddd48 on palladion-cpu."""
import json
import os
import subprocess
import tempfile
from pathlib import Path

import palladion as P
from palladion import timeline as TL
from palladion.animation.tests.test_updater_emit import dot, mover
from palladion.core import nodes as N
from palladion.timeline.compile import Compiler

PLD_IR = os.environ.get("PALLADION_PLD_IR")


def objects():
    return (P.Square(), P.Circle().shift(2 * P.RIGHT), P.Line(3 * P.LEFT, 3 * P.LEFT + P.UP),
            P.Arrow(P.DOWN, 2 * P.DOWN))


def noop(m, dt):
    pass


print("1. the ratchet's reading")
exported = sorted(n for n in P.__all__ if isinstance(getattr(P, n), type) and issubclass(getattr(P, n), P.Animation))
print(f"  exported Animation classes named *Updater*: {[n for n in exported if 'Updater' in n]}")
for label, make, timeline in (
        ("AddUpdater(a, noop)", lambda a: P.AddUpdater(a, noop), lambda x: TL.Sequential(x)),
        ("RemoveUpdater(a, noop)", lambda a: P.RemoveUpdater(a, noop), lambda x: TL.Sequential(x)),
        ("ClearUpdaters(a)", lambda a: P.ClearUpdaters(a), lambda x: TL.Sequential(x)),
        ("AddUpdater(a, noop), Wait(0.5)", lambda a: P.AddUpdater(a, noop), lambda x: TL.Sequential(x, TL.Wait(0.5)))):
    a, b, line, arrow = objects()
    try:
        x = make(a)
    except Exception as err:
        print(f"  {label}: made: {type(err).__name__}: {err}")
        continue
    fam = {k: {id(n) for n in o.family_nodes()} for k, o in (("a", a), ("b", b), ("line", line), ("arrow", arrow))}
    alone = set(Compiler._footprint(x))
    W: dict = {}
    fp = Compiler._footprint
    Compiler._footprint = staticmethod(lambda leaf: W.update(fp(leaf)) or fp(leaf))
    try:
        s = TL.Scene(fps=10, frame_clock="manim")
        s.add(a, b, line, arrow)
        s.timeline = timeline(x)
        s.to_wire()
        outcome = "builds"
    except Exception as err:
        outcome = f"{type(err).__name__}: {err}"
    finally:
        Compiler._footprint = staticmethod(fp)
    def which(ids):
        return sorted(k for k, f in fam.items() if f & ids) + (["own"] if ids - set().union(*fam.values()) else [])
    print(f"  {label}: footprint alone {which(alone)}; read in the build {which(set(W)) if W else '(not read)'}; "
          f"the build under frame_clock='manim': {outcome}")


def evaluate(s, key):
    wire = s.to_wire()
    if not PLD_IR:
        return None
    with tempfile.TemporaryDirectory() as d:
        w, p = Path(d) / "s.wire", Path(d) / "s.pldn"
        w.write_bytes(wire)
        r = subprocess.run([PLD_IR, "build", str(w), "-o", str(p)], capture_output=True, text=True)
        if r.returncode:
            return f"pld-ir build failed: {r.stderr.strip()}"
        dump = json.loads(subprocess.run([PLD_IR, "dump", str(p)], capture_output=True, text=True, check=True).stdout)
        ev = subprocess.run([PLD_IR, "evaluate", str(p)], capture_output=True, text=True, check=True).stdout
    i = {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if "key" in n}[key]
    return [round(float.fromhex(json.loads(line)["nodes"][i]["properties"]["translation"][0]), 3)
            for line in ev.splitlines()]


print("2. an updater under frame_clock='manim'")
print(f"  Compiler.frame_clock: {Compiler.__dict__.get('frame_clock')!r}")
for label in ("attached by a call", "attached by AddUpdater"):
    d = dot("d")
    if label == "attached by a call":
        d.add_updater(mover())
        tl = TL.Sequential(TL.Wait(0.5), TL.Wait(0.5))
    else:
        tl = TL.Sequential(TL.Wait(0.5), P.AddUpdater(d, mover()), TL.Wait(0.5))
    s = TL.Scene(fps=10, frame_clock="manim")
    s.add(d)
    s.timeline = tl
    steps = []
    real = N.Node.step

    def step(self, prop, fn, **kw):
        steps.append((getattr(self, "key", None), prop))
        return real(self, prop, fn, **kw)

    N.Node.step = step
    try:
        xs = evaluate(s, "d")
        print(f"  {label}, Sequential(Wait(0.5), [AddUpdater,] Wait(0.5)): builds; step clips {steps}; "
              f"x per frame {xs}")
    except Exception as err:
        print(f"  {label}: {type(err).__name__}: {err}")
    finally:
        N.Node.step = real
