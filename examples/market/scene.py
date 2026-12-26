"""Noon in Syene: from under a palm, past a mother and her child, over a square full of people, to a well.

One camera goes 9.7 m through a painted world. The square is two paintings from above that lie flat (`lay_flat`, `lay_on`);
everybody stands on it (`stand_on`) at a place in metres, drawn in true size; the well is built of planes, its stones round
the outside, its rim lying at knee height, its inside turned to the light. The lens is open: what the child runs past is
soft, and the focus stays with him until he reaches what he looks at. Drawn figures stay sharp while the camera moves,
scenery blurs. The light on the water and in the well is above white, and the finish makes it glow.

The paintings are the ones of the shot that was approved on 2026-12-24 (`spikes/c4-camera`), exported to PNG files with a
table of places; they are not in the repository. `PALLADION_MARKET_ART` says where they are.
"""

import json
import os
import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[2] / "python"), str(Path(__file__).resolve().parents[1])]

import numpy as np  # noqa: E402

import palladion as P  # noqa: E402
import planes  # noqa: E402, F401  the words lay_flat, lay_on, stand_on until the SDK has them
from palladion import expr as X  # noqa: E402

ART = Path(os.environ.get("PALLADION_MARKET_ART", Path.home() / ".local/share/c4-market/art"))
PLACES = json.loads((ART / "places.json").read_text())
FPS, FRAMES = 24, 192
LENS = 1800 / 1920 * 16 / 9  # the focal length in heights of the frame, 33.75 mm on 36
EYE_X = PLACES["camera"][0][0]  # where the camera first stands, to the side: the plans begin under it
WELL = dict(x=.2 - EYE_X, z=17.0, outer=1.35, inner=1.01, rim=.68, deep=2.2)
FLAT = dict(fill_opacity=1, stroke_width=0)


def over_time(values):
    """A value that goes through `values`, one a frame."""
    table = X.SampledTable(0, len(values) - 1, values)
    return lambda t: X.sampled(table, X.clip(t * FPS, 0, len(values) - 1))


def filled(values):
    """The gaps in a list, where a thing is not in the picture, take its neighbour's value."""
    got = [v for v in values if v is not None]
    out, last = [], got[0]
    for v in values:
        last = last if v is None else v
        out.append(last)
    return out


# -- the paintings -------------------------------------------------------------------------------------
def painting(name):
    """A layer of the art in metres, with the point of the ground under it at the origin: one picture, or a row of them."""
    of = PLACES["layers"][name]
    foot = of["foot"]
    pictures = []
    for i in range(1 + max(s for s in of["shows"] if s is not None)):
        one = P.ImageMobject(str(ART / name / f"{i + 1:04d}.png"), width=of["size"][0] * of["mpp"])
        pictures.append(one.shift(-one.at_pixel(*foot)))
    shows = of["shows"]
    if len(pictures) == 1:
        thing = pictures[0]
    else:
        thing = P.Drawings(pictures)
        which = X.SampledTable(0, FRAMES - 1, filled(shows))
        thing.set(drawing=X.sampled(which, X.clip(X.floor(X.time() * FPS + .01), 0, FRAMES - 1)))
    if None in shows:
        seen = X.SampledTable(0, FRAMES - 1, [float(s is not None) for s in shows])
        thing.set_opacity(X.sampled(seen, X.clip(X.floor(X.time() * FPS + .01), 0, FRAMES - 1)))
    if of["peak"] > 1.01:
        thing.set_brightness(of["peak"])  # the files hold what is above white below it
    return thing


def place_of(name):
    """Where on the square it stands, to the right and ahead: numbers, or values that change for one who goes."""
    of = PLACES["layers"][name]
    x, z = [v - EYE_X for v in filled(of["x"])], filled(of["depth"])
    if np.ptp(x) < 1e-3 and np.ptp(z) < 1e-3:
        return x[0], z[0]
    return over_time(x)(X.time()), over_time(z)(X.time())


# -- the well ------------------------------------------------------------------------------------------
def round_wall(square, files, size, radius, top, height, sides, far, brightness):
    """A painting that goes round the well, on as many upright planes as it has sides; only those the camera can see. Several
    files are drawings that come round, twelve a second."""
    wide, high = size
    out, edges = [], [round(wide * i / sides) for i in range(sides + 1)]
    for i in range(sides):
        a = (i + .5) / sides * P.TAU - P.PI  # 0 is towards us, and the painting begins at the far side
        if (np.cos(a) < -.02) != far:
            continue
        flat = radius * np.cos(P.PI / sides)
        x, z = WELL["x"] + flat * np.sin(a), WELL["z"] - flat * np.cos(a)
        drawn = [P.ImageMobject(str(ART / "well" / file), width=2.004 * radius * np.sin(P.PI / sides), crop=(edges[i], 0, edges[i + 1] - edges[i], high))
                  .stretch_to_fit_height(height) for file in files]
        side = drawn[0]
        if len(files) > 1:
            side = P.Drawings(drawn).set(drawing=X.mod(X.floor(X.time() * 12 + .01), len(files)))
        side.set_brightness(brightness)
        out.append(side.stand_on(square, at=(x, z), foot=side.get_top(), above=top).rotate(a, axis=P.UP))
    return out


class HOME:
    """Where the eye first stands, over the square, and what the frame shows there."""

    _, eye, _, horizon_px = PLACES["camera"][0]
    ahead = 8 * LENS  # how far ahead of the eye a metre is a unit
    horizon = 4 - horizon_px / 135


def build():
    scene = P.Scene(fps=FPS, background="#fdfaf2")
    camera = scene.camera
    camera.set(fov=2 * np.arctan(.5 / LENS), lens_shift=(0, -HOME.horizon))

    # The square: its far part painted coarser, its near part finer, both cut open where the well goes down.
    hole = P.Circle(WELL["inner"] + .1).move_to((WELL["x"], WELL["z"], 0))
    grounds = []
    for name in ("ground-wide", "ground-near"):
        of = PLACES["layers"][name]
        mpp = 1 / 46 if name == "ground-wide" else 1 / 190
        (w, h), (fx, fy) = of["size"], of["foot"]
        sheet = P.Rectangle(width=w * mpp, height=h * mpp).move_to(((w / 2 - fx) * mpp - EYE_X, of["depth"][0] + (fy - h / 2) * mpp, 0))
        paint = P.ImagePaint(str(ART / name / "0001.png"), width=w * mpp)
        ground = P.Difference(sheet, hole, fill_color=paint, **FLAT)
        grounds.append(ground.set_brightness(of["peak"]))
    square, near = grounds
    square.lay_flat(below=HOME.eye)
    near.lay_on(square)
    scene.add(square, near)

    # The well, from the inside out.
    lit = PLACES["well"]
    inside = round_wall(square, [f"lit-{n:02d}.png" for n in range(16)], (1950, 506), WELL["inner"], WELL["rim"], WELL["deep"], 48, True, 2.4)
    outside = round_wall(square, ["wall.png"], (1950, 156), WELL["outer"], WELL["rim"], WELL["rim"], 48, False, lit["wall"])
    ring = P.Annulus(inner_radius=WELL["inner"], outer_radius=WELL["outer"], fill_opacity=1, stroke_width=2.5, stroke_color="#2b1a14",
                     fill_color=P.ImagePaint(str(ART / "well" / "rim.png"), width=2 * WELL["outer"]))
    rim = ring.set_brightness(lit["top"]).move_to((WELL["x"], WELL["z"], 0)).lay_flat(below=HOME.eye - WELL["rim"], near=WELL["z"] - WELL["outer"])
    # Its outline in ink: round the foot, and where the round wall turns away from the eye, which goes with the eye.
    foot = P.Circle(WELL["outer"] + .004, stroke_width=3, stroke_color="#2b1a14").move_to((WELL["x"], WELL["z"], 0)).lay_on(square)
    way = np.array(PLACES["camera"])
    to_eye = way[:, [0, 2]] - way[0, [0, 2]] - (WELL["x"], WELL["z"])
    middle, aside = np.arctan2(to_eye[:, 1], to_eye[:, 0]), np.arccos(WELL["outer"] / np.hypot(*to_eye.T))
    sides = []
    for a in (middle - aside, middle + aside):
        x, z = (over_time(v)(X.time()) for v in (WELL["x"] + WELL["outer"] * np.cos(a), WELL["z"] + WELL["outer"] * np.sin(a)))
        ink = P.Rectangle(width=.016, height=WELL["rim"], fill_color="#2b1a14", **FLAT)
        sides.append(ink.stand_on(square, at=(x, z), foot=ink.get_bottom()))
    scene.add(foot, *inside, *outside, *sides, rim)

    # Who and what stands on the square, who bends over the well, and what lies beyond it.
    things = {}
    for name, of in PLACES["layers"].items():
        if name.startswith("ground"):
            continue
        thing, at = painting(name), place_of(name)
        still = dict(motion_blur=False) if of["figure"] else {}
        if name in ("well-far", "well-left", "well-right") or filled(of["depth"])[0] > 40:
            thing.stand_on(square, at=at, foot=P.ORIGIN, above=0, **still)
        else:
            thing.stand_on(square, at=at, foot=P.ORIGIN, **still)
        things[name] = thing
    scene.add(*things.values())

    # The way through: in under the palm, past the mother, over the square to the well.
    t = X.time()
    side, up, forward = (over_time(way[:, k] - way[0, k])(t) for k in range(3))
    camera.travel(forward, aside=side, up=up)
    camera.lens_shift = (0, over_time(way[:, 3] / 135 - 4)(t))
    camera.focus = things["kid"]
    camera.aperture = .0281

    camera.set(bloom=1, bloom_from=1.35, halation=1, grain=1, contrast=1.22, contrast_around=.92, saturation=1.05, exposure=-.26)
    # The tooth and the tone of the paper: a shader of our own, for a sheet that multiplies can't lie over the finished world.
    camera.add_effects(P.ShaderEffect(Path(__file__).parent / "paper.slang", "Sheet", paper=str(ART / "paper.png"), smooth=P.ShaderSampler(smooth=True),
                                      white=1.05, frame=(8 * 16 / 9, 8)))
    s = 1 / FPS
    scene.play(P.Wait(FRAMES * s),
               camera.animate(run_time=34 * s).set(exposure=-.02).at(20 * s),
               camera.animate(run_time=44 * s).set(aperture=.0165).at(48 * s),
               camera.animate(run_time=34 * s).set(focus=WELL["z"]).at(128 * s))
    return scene


if __name__ == "__main__":
    P.run(build())
