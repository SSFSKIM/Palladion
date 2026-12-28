"""A made asset as whoever approves it sees it: twelve pictures drawn by the engine, on one page.

`python3 -m palladion.assets.sheet FILE --body person --out DIR` writes `DIR/sheet.storyboard.1.png`. FILE is a GLB, the folder of an asset of
several files, or a figure's. A thing and what has no bones are seen from all around and near; a person or a creature acts besides, which is where a body that was
made by a model fails: hands that close, knees that bend, lids that shut."""

from __future__ import annotations

import argparse
import math
import sys
import tomllib
from pathlib import Path

import palladion as P
from palladion.assets import Asset
from palladion.figures import going

D = P.DEGREES
EVERY = 2  # seconds from picture to picture: a pose is there long before its own
AROUND = (-60, -90, 0, 90, 180, -120)


class _Candidate(Asset):
    """An asset that no scene asked for yet: its files, wherever they lie."""

    scaled, asset_id = 1.0, "it"

    def __init__(self, main: Path, beside: dict[str, Path]):
        self.main, self.beside = main, beside

    def _shown(self) -> tuple[bytes, dict[str, Path]]:
        return self.main.read_bytes(), self.beside


def scene_of(file: str | Path, body: str | None = None) -> P.Scene:
    """The scene whose pictures at 0, 2, 4 … seconds are the sheet."""
    at = Path(file)
    figure = at.is_dir() and any(at.glob("*.rig.json"))
    main = at if figure else next((p for kind in ("*.glb", "*.gltf") for p in sorted(at.glob(kind))), None) if at.is_dir() else at
    if main is None:
        raise SystemExit(f"{file}: no GLB in it")
    beside = {str(p.relative_to(at)): p for p in at.rglob("*") if p.is_file()} if at.is_dir() and not figure else {}
    scene = P.Scene(fps=12, theme=P.Theme(pixel_width=1080, pixel_height=1080), background="#6d7075")
    scene.add(P.Mobject(_fill()))
    if figure:
        _figure(scene, P.Figure(str(at), alive=0, blinking=0), body or "creature")
    elif body is None:
        _thing(scene, P.Model(_Candidate(main, beside)))
    else:
        from .figures import _made

        card = tomllib.loads(beside["card.toml"].read_text()) if "card.toml" in beside else {}
        _figure(scene, P.Figure(str(_made("it", main.read_bytes(), card, 1.0, {}, "it")), alive=0, blinking=0), body)
    return scene


def _fill():
    from palladion.core import Light

    return Light(kind="fill", color="#787c84")


def _lamps(scene, size: float, middle) -> None:
    """Two lamps that stand still, large and near enough to show what a surface does."""
    from palladion.core import Light

    for at, lux, color in (((-1.4, -2.0, 1.9), 5, "#fff2e2"), ((1.9, 1.2, 1.2), 3, "#dfe8ff"), ((1.6, -1.8, .4), 1.2, "#ffffff")):
        lamp = Light(kind="rectangle", size=(size, size), casts_shadows=True)
        lamp.translation, lamp.color = tuple(m + size * v for m, v in zip(middle, at)), color
        scene.add(P.Mobject(lamp.aim(middle, illuminance=lux)))


def _shots(scene, shots) -> list:
    view = scene.camera
    view.set(**shots[0])
    return [view.animate(run_time=0).set(**s).at(EVERY * k - .5) for k, s in enumerate(shots) if k]


def _thing(scene, it) -> None:
    low, high = (it.get_corner(c) for c in ((-1, -1, -1), (1, 1, 1)))
    middle = tuple((a + b) / 2 for a, b in zip(low, high))
    size = max(float(b - a) for a, b in zip(low, high))
    _lamps(scene, 1.6 * size, middle)
    across = max(size, .82 * math.dist(low, high))  # a crate reaches further at its corners than along any edge
    whole = dict(look_at=middle, distance=3.3 * across, fov=20 * D, elevation=12 * D)
    near = whole | dict(distance=2.0 * size)
    shots = [whole | dict(azimuth=a * D) for a in AROUND] + [
        whole | dict(azimuth=-90 * D, elevation=80 * D), whole | dict(azimuth=-90 * D, elevation=-60 * D),
        *(near | dict(azimuth=a * D, elevation=e * D) for a, e in ((-60, 25), (30, 10), (120, 25), (-150, 5)))]
    scene.add(it)
    scene.play(P.Wait(EVERY * len(shots)), *_shots(scene, shots))


def _figure(scene, it, body: str) -> None:
    low, high = (it.get_corner(c) for c in ((-1, -1, -1), (1, 1, 1)))
    x, y, _ = middle = tuple(float(a + b) / 2 for a, b in zip(low, high))
    size, ground = max(float(b - a) for a, b in zip(low, high)), float(low[2])
    _lamps(scene, 1.4 * size, middle)
    aloft = going.never_lands(it.plain)
    if not aloft:  # the floor would cut off the downstroke
        scene.add(P.Box(12 * size, 12 * size, .02 * size, color="#7a7d82", roughness=.9).move_to((x, y, ground - .01 * size)))
    scene.add(it)
    whole = dict(look_at=middle, distance=3.3 * size, fov=20 * D, elevation=8 * D)
    face = dict(look_at=it["head"], fov=20 * D, elevation=3 * D, distance=(.9 if body == "person" else 1.5) * size)
    acts, shots = {}, []

    def cell(shot: dict, azimuth: float, pose: dict | None = None, after: dict | None = None) -> None:
        """One picture: the shot, the pose that is there by then, and what it goes back to."""
        now = EVERY * len(shots)
        if pose:
            acts[now - .5] = pose
        if after:
            acts[now + .9] = after
        shots.append(shot | dict(azimuth=azimuth * D))

    known = {k: v.split(", ") for k, _, v in (line.partition(": ") for line in it.words().splitlines()[1:])}
    cell(whole, -60)
    cell(whole, 0)
    cell(whole, 90)
    cell(face, -65)
    plays = []
    if body == "person":
        if "mouth" in known:
            cell(face, -90, {"mouth": "ah", "brows": "up"}, {"mouth": "rest", "brows": "rest"})
        else:
            cell(face, 0)
        if "shut" in known.get("eyes", ()):
            cell(face, -90, {"eyes": "shut"}, {"eyes": "rest"})
        else:
            cell(face, -90, {"head": {"turn": .5, "tilt": .15}}, {"head": {"turn": 0, "tilt": 0}})
        there = (x - .10 * size, float(low[1]) - .15 * size, ground + .74 * size)
        hand = dict(look_at=there, fov=20 * D, distance=.85 * size, elevation=12 * D)
        cell(hand, -150, {"right hand": {"at": there, "palm": "in", "fingers": "forward", "open": 1}})
        cell(hand, -150, {"right hand": {"at": there, "palm": "in", "fingers": "forward", "open": 0, "fist": 1}}, {"right hand": {"at": "right side", "fist": 0, "relaxed": 1}})
        cell(whole, -60, {"left hand": {"at": (x + .12 * size, y - .1 * size, ground + 1.0 * size), "palm": "forward", "fingers": "up"}}, {"left hand": {"at": "left side"}})
        seat = P.Box(.26 * size, .22 * size, .27 * size, color="#55585e").move_to((x, y + .16 * size, ground + .135 * size))
        plays.append(P.Add(seat).at(EVERY * len(shots) - 1.4))
        cell(whole, -40, {"hips": {"at": seat}}, {"hips": {"at": None}})
    else:
        cell(face, -90)
        cell(face, -90, {"head": {"turn": .5, "nod": .15}}, {"head": {"turn": 0, "nod": 0}})
        if winged := "wings open" in known.get("its own words", ()):  # shut and near, open, and at both ends of a stroke
            high, wide = float(high[2]) - ground, dict(look_at=(x, y, middle[2] + .15 * size), distance=3.6 * size, fov=20 * D)
            cell(dict(look_at=(x, y, ground + .55 * high), fov=20 * D, distance=2.9 * high, elevation=10 * D), -20, {"wings open": 0} if aloft else None)
            cell(wide | dict(elevation=40 * D), -70, {"wings open": 1})
            cell(wide | dict(elevation=3 * D), -130, {"flaps": .9, "in flight": 1})
            cell(wide | dict(elevation=35 * D), 50, {"flaps": -.8, "wings bent": -.4}, {"wings open": 1 if aloft else 0, "flaps": 0, "wings bent": 0, "in flight": 1 if aloft else 0})
        else:
            cell(whole, -40, {"head": {"turn": -.4, "nod": -.4}}, {"head": {"turn": 0, "nod": 0}})
        for word in () if winged else known.get("its own words", [])[:3]:
            cell(whole, -40, {word: 1}, {word: 0})
    stands = EVERY * len(shots) - 1.1
    walks = "left foot" in known.get("hands and feet", ()) or any(limb.limb.stands for limb in it.plain.chains.values())
    scene.play(P.Wait(stands), P.Act(it, acts), *plays, *_shots(scene, shots))
    if walks or aloft:  # two shots of where it is then: the camera stays where a part of a figure was, and doesn't follow it
        far, long, view = 2.1 * size, 3.9, scene.camera
        one, two = (whole | dict(look_at=(x, y - far * (EVERY * k + 1.1) / long, middle[2]), azimuth=a * D) for k, a in ((0, -30), (1, -150)))
        view.set(**one)
        scene.play(P.Walk(it, by=far, run_time=long), view.animate(run_time=0).set(**two).at(EVERY * (len(shots) + 1) - .4))


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(prog="python3 -m palladion.assets.sheet", description=__doc__.splitlines()[0])
    p.add_argument("file", help="a GLB, the folder of an asset of several files, or a figure's")
    p.add_argument("--body", help="how it acts: person, or a creature's body; a thing doesn't")
    p.add_argument("--out", required=True)
    told = p.parse_args(argv)
    named = Path(told.out) / "sheet.py"  # what the pictures are called after
    return P.run(scene_of(told.file, told.body), ["--storyboard", "--every", str(EVERY), "--size", "560x560", "--out", told.out], script=named)


__all__ = ["main", "scene_of"]

if __name__ == "__main__":
    sys.exit(main())
