"""The same lesson as scene.py beside it, as a list of shots: each is the library's script unchanged, with what is said over
it, in a scene of its own. `python3 film.py --scene physics` is that shot's own edit loop. See ../film.md.
"""
from fractions import Fraction
from functools import partial
import importlib.util
import json
from pathlib import Path

import palladion as P

HERE = Path(__file__).resolve().parent
PLAN = json.loads((HERE/"film.json").read_text())
FPS = 30


def shot(part):
    spec = importlib.util.spec_from_file_location(part["name"], HERE/part["script"])
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    scene = module.build()
    said = [scene.narrate(f"narr/{n['id']}", n["text"], key=n["id"], **n["voice"]).at(Fraction(n["in_shot"], FPS))
            for n in PLAN["narration"] if n["shot"] == part["name"]]
    held = [P.Wait(Fraction(part["frames"], FPS))] if part["held"] else []
    picture = scene.timeline
    scene._plays.clear()  # an author would speak inside the plays; here the shot's script stays as it is
    scene.timeline = P.Parallel(picture, *held, *said)
    return scene


if __name__ == "__main__":
    P.run(P.Film(*(P.Shot(partial(shot, part), name=part["name"]) for part in PLAN["shots"])))
