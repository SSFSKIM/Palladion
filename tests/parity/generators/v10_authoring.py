"""What the pinned release does with each authoring-grid cell (C3 composite, V10's grid in
tests/parity/authoring/), made offline with Manim CE 0.20.1.

Run with the pinned release's interpreter, never as a test:
    <manim venv>/bin/python -I tests/parity/generators/v10_authoring.py
For every animation class the release exports (an `Animation` subclass, less the recipe's
wrappers) and every subject kind of the grid, it plays the cell of tests/parity/authoring/recipe.py
(the subjects, the call and the setup the SDK's side plays, over the release's names and its
adapters below), as the grid plays it: the animation then a half-second wait in one play
(`Succession(animation, Wait(0.5))`), with the release's `dry_run`, which runs every animation's
begin, every frame's interpolation and the finish, and writes no frame. A case records "ok" or
the type of the exception the release raised making or playing the animation, and for "ok",
`changes`: whether anything drawn (each member's points, fill, stroke and stroke width, over
everything on screen, in no order) differs between before the play, any frame of it, and after it;
and `rests`: whether the subject ends the play drawn as a fresh one at rest is.

A subject the release cannot make, or a still scene of a kind's subjects it cannot play, stops
the run: that is the environment's or the fixture's failure (no TeX, say), never a refusal.
It also stops when the recipe's `INTRODUCES` disagrees with the release's own `introducer`.
It writes tests/parity/goldens/v10_authoring.json with `recipe`, the digest of recipe.py the
cells came from (the grid's test holds it to the file).
"""

import contextlib
import hashlib
import io
import json
import pathlib
import sys
import tempfile

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tests/parity/generators"), str(ROOT / "tests/parity/authoring")]

import manim  # noqa: E402
from manim import Scene, Succession, Surface, VGroup, Wait, tempconfig  # noqa: E402

import _golden  # noqa: E402
import recipe  # noqa: E402

assert manim.__version__ == "0.20.1", manim.__version__
GENERATOR = "tests/parity/generators/v10_authoring.py"
RECIPE = ROOT / "tests/parity/authoring/recipe.py"


def namespace() -> dict:
    """The release's names and the recipe's adapters: a layout is the release's arrangement of
    the same two items, a group node its group, a surface its `Surface` (shown as it is)."""
    ns = {k: getattr(manim, k) for k in dir(manim) if not k.startswith("_")}
    ns.update(_flex=lambda a, b: VGroup(a, b).arrange(manim.RIGHT, buff=0.5),
              _grid=lambda a, b: VGroup(a, b).arrange_in_grid(cols=2, buff=0.5),
              _world=lambda a, b: (VGroup(a, b), []),
              _surface=lambda: (Surface(lambda u, v: np.array([u, v, 0.0]), u_range=[-1, 1], v_range=[-1, 1],
                                        resolution=(4, 4)), []))
    return ns


def classes() -> list[str]:
    return sorted(n for n in dir(manim) if not n.startswith("_") and isinstance(getattr(manim, n), type)
                  and issubclass(getattr(manim, n), manim.Animation) and n not in recipe.WRAPPERS)


def family(m) -> tuple:
    """What one subject draws, as `drawn` gives each member, in no order, to a thousandth: the
    grid's tolerance for a subject at rest."""
    return tuple(sorted(_member(x, 3) for x in m.family_members_with_points()))


def _member(m, places: int = 6) -> bytes:
    def r(v):
        a = np.round(np.asarray(v, dtype=float), places)
        return (a + 0.0).tobytes()  # no negative zero
    parts = [r(m.points)]
    for attr in ("fill_rgbas", "stroke_rgbas", "rgbas"):
        v = getattr(m, attr, None)
        if v is not None:
            parts.append(r(v))
    parts.append(repr(round(float(getattr(m, "stroke_width", 0.0) or 0.0), places)).encode())
    return b"|".join(parts)


def drawn(scene) -> tuple:
    """What the scene draws, as bytes per member with points: its points, fill and stroke colours
    with their opacities, and its stroke width, rounded to a millionth; sorted, so the order the
    scene keeps its members in is not a change of the picture."""
    return tuple(sorted(_member(m) for top in scene.mobjects for m in top.family_members_with_points()))


def _config(media: str):
    """The release's dry run, with no play cache: hashing a play for the cache serialises the
    animation's callbacks and their closures, which is the cache's concern and not the cell's."""
    return tempconfig({"dry_run": True, "disable_caching": True, "media_dir": media, "frame_rate": 30,
                       "verbosity": "CRITICAL", "progress_bar": "none"})


def preflight(ns, media: str) -> None:
    """Every kind's subjects made and held in a still scene; a failure ends the run."""
    for kind in recipe.KINDS:
        s, roots, shown, s2, roots2 = recipe.subjects_of(ns, "Swap", kind)

        class Still(Scene):
            def construct(self):
                self.add(*shown, *roots, *roots2)
                self.wait(0.5)

        try:
            with _config(media), contextlib.redirect_stdout(io.StringIO()):
                Still().render()
        except Exception as e:
            sys.exit(f"the {kind} subjects do not make a still scene in the release: {type(e).__name__}: {e}")


def outcome(ns, name: str, kind: str, media: str) -> dict:
    s, roots, shown, s2, roots2 = recipe.subjects_of(ns, name, kind)  # outside the try: a fixture's failure ends the run
    at_rest = family(recipe.subjects_of(ns, name, kind)[0])
    states: list[tuple] = []
    ended: list[tuple] = []

    class Cell(Scene):
        def construct(self):
            a = recipe.animation(ns, name, s, s2)
            if bool(getattr(a, "introducer", False)) != (name in recipe.INTRODUCES):
                raise SystemExit(f"recipe.INTRODUCES is wrong about {name}: the release says introducer={a.introducer}")
            first = recipe.added(name, roots, shown, roots2)
            if first:
                self.add(*first)
            states.append(drawn(self))
            self.play(Succession(a, Wait(0.5)))
            states.append(drawn(self))
            ended.append(family(s))

        def update_to_time(self, t):
            super().update_to_time(t)
            states.append(drawn(self))

    try:
        with _config(media), contextlib.redirect_stdout(io.StringIO()):
            Cell().render()
    except Exception as e:  # noqa: BLE001 - what the release raises, whatever it is
        return {"manim": type(e).__name__}
    return {"manim": "ok", "changes": len(set(states)) > 1, "rests": ended == [at_rest]}


def main() -> None:
    ns = namespace()
    cases = []
    with tempfile.TemporaryDirectory(prefix="pld-v10-authoring-") as media:
        manim.config.media_dir = media  # TeX and text caches of subjects made outside a play go here too
        preflight(ns, media)
        for name in classes():
            for kind in recipe.KINDS:
                cases.append({"class": name, "kind": kind, **outcome(ns, name, kind, media)})
    path = _golden.write("v10_authoring", cases, GENERATOR)
    doc = json.loads(path.read_text())
    doc["recipe"] = hashlib.sha256(RECIPE.read_bytes()).hexdigest()
    path.write_text(json.dumps(doc, indent=1, sort_keys=True) + "\n")
    refused = [c for c in cases if c["manim"] != "ok"]
    still = [c for c in cases if c["manim"] == "ok" and not c["changes"]]
    print(f"{path.relative_to(ROOT)}: {len(cases)} cells, {len(refused)} the release refuses, "
          f"{len(still)} it plays with nothing drawn changing")


if __name__ == "__main__":
    main()
