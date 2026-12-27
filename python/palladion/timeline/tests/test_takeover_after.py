"""What follows plays whose animations of one object overlapped: a morph, or a paint over what follows a value."""

from __future__ import annotations

import json
import random
import subprocess
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.mobject import STROKE_WIDTH_UNIT, plain_reads

FPS = 10


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


def _evaluated(pld_ir, s, tmp_path, name):
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        return Evaluated(pld_ir.exe, s, tmp_path, name)


# -- a morph -----------------------------------------------------------------------------------------------------------
PAINT = {
    "fill": lambda a, r, kw: a.animate(**kw).set_fill(opacity=.2 + r / 5),
    "colour": lambda a, r, kw: a.animate(**kw).set_color([P.RED, P.BLUE, P.GREEN][round(r)]),
    "opacity": lambda a, r, kw: a.animate(**kw).set_opacity(.3 + r / 5),
    "stroke": lambda a, r, kw: a.animate(**kw).set_stroke(width=2 + 2 * r),
    "accent": lambda a, r, kw: P.Indicate(a, run_time=kw["run_time"]),
    "shine": lambda a, r, kw: a.animate(**kw).set_brightness(.1 + r / 3),
}
MOVES = {
    "shift": lambda a, r, kw: a.animate(**kw).shift(P.UP * r),
    "to": lambda a, r, kw: a.animate(**kw).move_to((r, -r, 0)),
    "turn": lambda a, r, kw: P.Rotate(a, r, **kw),
    "scale": lambda a, r, kw: a.animate(**kw).scale(1 + r / 4),
}
AWAY = [P.FadeOut, P.Uncreate, P.Unwrite]
BACK = [P.FadeIn, P.Create, P.Write, P.DrawBorderThenFill]
MORPHS = {
    "Transform": lambda a, c, kw: P.Transform(a, c, **kw),
    "ReplacementTransform": lambda a, c, kw: P.ReplacementTransform(a, c, **kw),
    "FadeTransform": lambda a, c, kw: P.FadeTransform(a, c, **kw),
    "TransformFromCopy": lambda a, c, kw: P.TransformFromCopy(a, c, **kw),
    "TransformMatchingShapes": lambda a, c, kw: P.TransformMatchingShapes(a, c, **kw),
}


def _play(rng, a, moves) -> list:
    """Animations of `a` that overlap, and leave it there."""
    def some(kinds):
        return [kinds[rng.choice([*kinds])](a, rng.choice([.5, 1., 2.]), {
            "run_time": rng.choice([.3, .5, .8, 1.2]), "rate_func": rng.choice([P.linear, P.smooth])}).delay(rng.randint(0, 9) / FPS)
            for _ in range(rng.randint(2, 3))]

    way = rng.random()
    if way < .4:
        return some(PAINT)
    if way < .7:
        return some(moves)
    if way < .8:
        return some(PAINT) + some(moves)
    away = rng.random() < .7
    return [(rng.choice(AWAY) if away else rng.choice(BACK))(a, run_time=1),
            rng.choice(BACK)(a, run_time=rng.choice([.4, 1.])).delay(rng.randint(1, 9) / FPS)]


PROPS = ("opacity", "brightness", "fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "trim_start", "trim_end")


def _drawn(film, frame) -> list:
    """The points and the paint of each path on the screen."""
    out = []
    for x in film.frames[frame].values():
        if x["visible"] and "Path" in x["geometry"]["kind"] and float.fromhex(x["opacity"]) > 1e-9:
            paint = [float.fromhex(v) for p in PROPS for v in x["properties"][p]]
            out.append((film.points_of(x), np.array([float.fromhex(x["opacity"]), *paint])))
    return out


@pytest.mark.parametrize("morph", MORPHS)
@pytest.mark.parametrize("block", range(3))
def test_a_morph_starts_from_what_animations_that_overlapped_left(block, morph, pld_ir, tmp_path):
    for seed in range(block * 8, block * 8 + 8):
        rng = random.Random(seed)
        films, left = [], None
        for plays in (True, False):
            s, a = P.Scene(fps=FPS), P.Rectangle(width=2, height=1, color=P.RED, fill_opacity=.8, key="a")
            c = P.Circle(1, color=P.BLUE, fill_opacity=.4, key="c").shift(P.RIGHT * 2)
            s.add(a)
            if plays:
                for _ in range(rng.randint(1, 3)):
                    s.play(*_play(rng, a, {k: v for k, v in MOVES.items() if (k, morph) != ("turn", "FadeTransform")}))  # a shear
                s.wait(.1)
            else:
                for p, v in left.items():
                    setattr(a.node, p, v if len(v) > 1 else v[0])
                s.wait(.2)
            s.play(MORPHS[morph](a, c, {"run_time": .8, "rate_func": P.linear}))
            s.wait(.1)
            films.append(_evaluated(pld_ir, s, tmp_path, f"f{seed}{plays}"))
            if plays:
                start = len(films[0].frames) - 10
                left = {p: tuple(films[0].prop("a", p, start)) for p in ("translation", "rotation", "angle", "scale", *PROPS)}
        for f in range(-10, 0):
            x, y = (_drawn(film, f) for film in films)
            assert len(x) == len(y), (seed, f)
            for (p, look), (q, wanted) in zip(x, y):
                np.testing.assert_allclose(p, q, atol=1e-5, err_msg=f"{seed} at {f}")
                np.testing.assert_allclose(look, wanted, atol=1e-5, err_msg=f"{seed} at {f}")


# -- a paint over what follows a value ---------------------------------------------------------------------------------
@pytest.mark.parametrize("prop, unit", [("fill_opacity", 1.), ("stroke_width", STROKE_WIDTH_UNIT)])
@pytest.mark.parametrize("block", range(4))
def test_paints_that_overlap_over_a_value_that_walks(block, prop, unit, pld_ir, tmp_path):
    """The last to start has the property until its own end, from where it finds it; then the value has it again."""
    fill = prop == "fill_opacity"

    def put(x, v):
        return x.set_fill(opacity=v) if fill else x.set_stroke(width=v)

    for seed in range(block * 15, block * 15 + 15):
        rng = random.Random(seed)
        s, a, k = P.Scene(fps=FPS), P.Square(1.5, color=P.RED, fill_opacity=1, key="a"), P.ValueTracker(1.)
        s.add(a, k)
        put(a, k.value)
        begins, takes, to = rng.randint(0, 8), rng.choice([5, 10, 20]), rng.choice([.1, .5, .9])
        acts = [(rng.randint(0, 15), rng.choice([3, 5, 9, 14]), rng.randint(0, 10) / 10, rng.choice([P.linear, P.smooth]))
                for _ in range(rng.randint(1, 4))]
        s.play(k.animate(run_time=takes / FPS, rate_func=P.linear).set_value(to).delay(begins / FPS),
               *(put(a.animate(run_time=n / FPS, rate_func=rate), v).delay(at / FPS) for at, n, v, rate in acts))
        s.wait(.2)
        acts.sort(key=lambda x: x[0])

        def there(f, n):
            """The property at frame `f` with the first `n` of them."""
            while n and acts[n - 1][0] > f:
                n -= 1
            if n and f < acts[n - 1][0] + acts[n - 1][1]:
                at, length, v, rate = acts[n - 1]
                found = there(at, n - 1)
                return found + (v - found) * rate((f - at) / length)
            return 1 + (to - 1) * min(max((f - begins) / takes, 0), 1)

        film = _evaluated(pld_ir, s, tmp_path, f"f{seed}")
        got = [film.prop("a", prop, f)[0] / unit for f in range(len(film.frames))]
        np.testing.assert_allclose(got, [there(f, len(acts)) for f in range(len(got))], atol=1e-6, err_msg=f"{seed}: {acts}")


@pytest.mark.parametrize("other", ["a value", "another's"])
@pytest.mark.parametrize("first", [True, False])
def test_an_accent_over_a_paint_that_follows_is_in_a_frame_alone_too(pld_ir, tmp_path, first, other):
    s, a, k = P.Scene(fps=FPS), P.Square(1.5, color=P.RED, fill_opacity=.6, key="a"), P.ValueTracker(.2)
    b = P.Square(1, color=P.BLUE, fill_opacity=.2, key="b")
    s.add(k, a, b)
    goes = [lambda x: x.set_fill(opacity=k.value if other == "a value" else b.live.get_fill_opacity()), lambda x: x.set_fill(opacity=.9)]
    s.play(goes[not first](a.animate(run_time=1)), goes[first](a.animate(run_time=1, rate_func=P.there_and_back)).delay(.5),
           k.animate(run_time=.7).set_value(.1))
    s.wait(.2)
    film = _evaluated(pld_ir, s, tmp_path, "film")
    for f in (2, 7, 12, 15):
        (tmp_path / "one.wire").write_bytes(s.to_wire(at=f / FPS))
        subprocess.run([pld_ir.exe, "build", str(tmp_path / "one.wire"), "-o", str(tmp_path / "one.pldn")], check=True)
        dump = json.loads(subprocess.run([pld_ir.exe, "dump", str(tmp_path / "one.pldn")], check=True, capture_output=True, text=True).stdout)
        at = next(str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == "a")
        lines = subprocess.run([pld_ir.exe, "evaluate", str(tmp_path / "one.pldn")], check=True, capture_output=True, text=True).stdout
        got = json.loads(lines.splitlines()[f])["nodes"][at]["properties"]["fill_opacity"]
        assert [float.fromhex(v) for v in got] == pytest.approx(film.prop("a", "fill_opacity", f), abs=1e-9), f


# -- a leaving that is called off, of what follows a value ---------------------------------------------------------------
@pytest.mark.parametrize("then", [lambda a, **kw: P.FadeIn(a, **kw), lambda a, **kw: P.FadeIn(a, shift=P.RIGHT, **kw),
                                  lambda a, **kw: P.Create(a, **kw), lambda a, **kw: P.FadeOut(a, **kw)],
                         ids=["FadeIn", "FadeIn from the side", "Create", "FadeOut"])
@pytest.mark.parametrize("away", [{"shift": P.UP}, {"shift": P.UP, "scale": .5}, {"scale": .5}, {"target_position": (0, 3, 0)}],
                         ids=["shift", "both", "scale", "to a place"])
def test_what_follows_a_value_comes_back_from_a_leaving_as_what_stands_does(pld_ir, tmp_path, away, then):
    """It goes back the way it had gone, on what it follows. What takes no part of its place from it does as it does else."""
    seen = {}
    for follows in ("nothing", "a value", "a value that walks"):
        s, a, k = P.Scene(fps=FPS), P.Square(1, color=P.RED, fill_opacity=1, key="a"), P.ValueTracker(1.)
        s.add(a, k)
        a.move_to((1, 0, 0) if follows == "nothing" else (k.value, 0, 0))
        walks = follows == "a value that walks"
        s.play(P.FadeOut(a, run_time=1, rate_func=P.linear, **away), then(a, run_time=1).delay(.5),
               *([k.animate(run_time=1.5, rate_func=P.linear).set_value(2.5)] if walks else []))
        s.wait(.2)
        wires = {s.to_wire() for _ in range(5)}
        assert len(wires) == 1  # whatever the addresses its parts have in memory
        film = _evaluated(pld_ir, s, tmp_path, follows.replace(" ", ""))
        seen[follows] = [film.points("a", f) - (min(f / 10, 1.5) * walks, 0, 0) for f in range(17) if film.visible("a", f)]
    np.testing.assert_allclose(seen["a value"], seen["nothing"], atol=1e-5)
    if "target_position" not in away:
        np.testing.assert_allclose(seen["a value that walks"], seen["nothing"], atol=1e-5)
