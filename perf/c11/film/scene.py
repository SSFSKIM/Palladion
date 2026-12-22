"""A narrated lesson of about fifteen minutes: the library's own 2D shots, one after another, as one scene.

`python3 -m perf.c11.film stage DIR` puts this script beside copies of the shots, `film.json` and the narration's
lock, as an author's project holds them. Each shot is built by its own script, unchanged. Its clock and its anchors
count from the shot's start, everything it leaves on screen goes at its end, and one take after another is spoken
from there. See ../film.md.
"""
from fractions import Fraction
import importlib.util
import json
from pathlib import Path
import sys

import palladion as P
import palladion.expr as X
from palladion.mobject.handle import family_nodes
from palladion.timeline import animation

HERE = Path(__file__).resolve().parent
FPS = 30


class Cut(animation.Animation):
    """Takes `mobjects` off the screen at an instant: a hard cut. What is not on screen stays off."""
    introducer, remover, suspend_mobject_updating = False, True, False

    def __init__(self, *mobjects, key):
        super().__init__(P.Group(*mobjects), run_time=0, key=key)
        self.subjects = mobjects

    def introduces(self):
        return ()

    def removes(self):
        return self.subjects


def shot(name, path, start, own=None):
    """The shot's scene as its script makes it, its seconds counted from `start`, or read from `own`, a clock of its own."""
    clock, point = X.time, animation._point
    began = Fraction(start, FPS)
    X.time = (lambda: clock() - float(began)) if own is None else lambda: own.value
    animation._point = lambda at, *rest: point(at + began if isinstance(at, (int, float, Fraction)) else at, *rest)
    try:
        spec = importlib.util.spec_from_file_location(f"film_{name}", path)
        module = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = module
        spec.loader.exec_module(module)
        return module.build()
    finally:
        X.time, animation._point = clock, point


def shown(root):
    """Every object that an item under `root` puts on screen."""
    todo = [root]
    while todo:
        it = todo.pop()
        yield from it.introduces() if hasattr(it, "introduces") else ()
        if isinstance(it, (P.TransformFromCopy, P.ReplacementTransform)):
            yield it.target_mobject  # it says so itself only once the scene compiles
        todo += [*getattr(it, "items", ()), *getattr(it, "animations", ())]


def pieces(mobject):
    """What a plain group holds, since a replacement may have changed its members; anything else as it is."""
    if type(mobject) in (P.Group, P.VGroup):
        for m in mobject.submobjects:
            yield from pieces(m)
    else:
        yield mobject


def build():
    plan = json.loads((HERE/"film.json").read_text())
    picture, clocks, start = [], [], 0
    for part in plan["shots"]:
        name, end = part["name"], start + part["frames"]
        own = None
        if plan["clock"] == "own":  # a value that an animation drives from 0 to the shot's length in seconds
            own, length = P.ValueTracker(0.), Fraction(part["frames"], FPS)
            clocks.append(own.animate(run_time=length, rate_func=P.linear).set_value(float(length)).at(Fraction(start, FPS)))
        made = shot(name, HERE/part["script"], start, own)
        held = list(made._handles)
        made._edit([], "film", foreground=[])  # the film's scene holds them, so that they paint in one order
        off = list({id(m): m for h in [*held, *shown(made.timeline)] for m in pieces(h)}.values())
        for node in {id(n): n for n in family_nodes(off, name)}.values():
            if node.key:  # two shots may give the same one
                node.key = f"{name}.{node.key}"
        if held:
            picture.append(P.Add(*held, key=f"{name}.held").at(Fraction(start, FPS)))
        picture += [made.timeline, Cut(*off, key=f"{name}.cut").at(Fraction(end, FPS))]
        start = end
    scene = P.Scene(fps=FPS)
    speech = [scene.narrate(f"narr/{n['id']}", n["text"], key=n["id"], **n["voice"]).at(Fraction(n["frame"], FPS))
              for n in plan["narration"]]
    scene.timeline = P.Parallel(P.Sequential(*picture), *([P.Sequential(*clocks)] if clocks else []), *speech)
    return scene


if __name__ == "__main__":
    P.run(build())
