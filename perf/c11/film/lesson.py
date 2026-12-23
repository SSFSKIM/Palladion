"""What the shots of film_edit.py's film share: the two lines that are spoken, their voice, and a shot of the library with what is said over it."""
from fractions import Fraction
import importlib.util
from pathlib import Path
import sys

import palladion as P

HERE = Path(__file__).resolve().parent
FPS = 30
@SPOKEN@


def told(name, path, *, frames, said, held=0):
    """The shot of a library script as it is, `held` seconds longer, with a line from each frame that `said` names."""
    spec = importlib.util.spec_from_file_location(name + "_shot", HERE/path)
    module = sys.modules[spec.name] = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    scene = module.build()
    lines = [scene.narrate(f"narr/{key}", text, key=key, seed=seed, **VOICE).at(Fraction(at, FPS)) for at, key, (seed, text) in said]
    longer = [P.Wait(Fraction(frames, FPS) + held)] if held else []
    picture = scene.timeline
    scene._plays.clear()  # an author would speak inside the plays; here the library's script stays as it is
    scene.timeline = P.Parallel(picture, *longer, *lines)
    return scene
