"""`Scene.to_wire(at=...)`: one frame's own wire draws what the whole scene's does then, by
`frame_key`, a hash of the values drawn, over scenes made at random of what a core scene can hold."""

from __future__ import annotations

import json
import os
import random
import subprocess
from fractions import Fraction
from pathlib import Path

import numpy as np
import pytest

from palladion.core import nodes as N
from palladion.core import Copies, Scene, Table
from palladion.expr import floor, maximum, minimum, sin, time, where

ROOT = Path(__file__).resolve().parents[4]
PLD_IR = Path(os.environ.get("PALLADION_PLD_IR") or ROOT / "build/release/cpp/ir/pld-ir")
PLD_SCENE = Path(os.environ.get("PALLADION_PLD_SCENE") or ROOT / "build/release/bin/pld-scene")
SIZES = {"translation": 3, "scale": 3, "opacity": 1, "fill_color": 3, "stroke_width": 1, "trim_end": 1, "visible": 1}
PAINTS = {N.GradientStop: ("offset", "fill_color", "opacity"), N.LinearGradient: ("start", "end"),
          N.RadialGradient: ("start", "end")}
SIZES_OF_PAINT = {"offset": 1, "start": 3, "end": 3, "layer_opacity": 1}


def holds(a: N.Node, n: N.Node) -> bool:
    return n is a or (n.parent is not None and holds(a, n.parent))


def reshape(s: Scene, n: N.Path, source: N.Node, target: N.Node, during, choice: int | None = None) -> None:
    """`n` shows an outline that goes from what `source` draws to what `target` does over `during`, and stays; to its own
    drawing, `choice`, where `target` is itself, as that is at the end."""
    s.add(clock := N.Tracker())
    clock.tween("value", start=(0., 0.), to=(1., 0.), during=during)
    p = clock.read("value", 0)
    ends = N.OutlineEnd(source), N.OutlineEnd(target, choice, at_end=target is n)
    k = float(N.draw(n, N.Captured(*ends, during, (1 - p, 0., p, 0.))))
    at = s.beat(0)  # a choice holds for whole frames: it is set at an instant
    s.constrain(during.start, at.start, lo=0, hi=0)
    n.tween("choice", start=k, to=k, during=at)


def scene(seed: int, painted: bool = False) -> Scene:
    r = random.Random(seed)
    s = Scene(fps=10)
    beats = [s.beat(r.randrange(1, 9) / 10) for _ in range(r.randrange(2, 7))]
    if r.random() < .3:  # its lengths are the solver's
        beats.append(s.beat(.5, min=.2, max=.9))
    inner = s.par(*beats[:2]) if r.random() < .3 else None
    s.timeline = s.seq(*([inner] if inner else beats[:2]), *beats[2:])
    nodes: list[N.Node] = []  # each reads the ones before it alone, and a box that was read gets no more children
    boxed: list[N.Node] = []
    clocks: list[N.Node] = []  # each on over one beat, as (the seconds since its start, 1)
    for _ in range(r.randrange(3)):
        clocks.append(n := N.Tracker())
        s.add(n)
        n.follow("value", lambda t: (t, 1), during=r.choice(beats), release=r.random() < .7)
    slant = random.Random(1000 + seed)  # skews and drawing orders, apart: each scene is otherwise what it was
    whole = random.Random(2000 + seed)  # what the engine decides over the whole scene, as apart
    world = [False]  # whether one reads world coordinates, which a view group would change

    def number(reads: str = "now"):  # or "captured" too, or "none"
        x, k = r.randrange(1, 9) / 10, r.random()
        if k < .4:
            return x
        if k < .5:
            return x + sin(time() * x) / 9
        n = r.choice(nodes) if nodes and reads != "none" else None
        captured = reads == "captured" and r.random() < .5
        if n is None:
            return x
        if k < .9:
            prop = r.choice([c.prop for c in n._clips if c.prop.components] or [N.Node.opacity])
            return x + n.read(prop.name, r.randrange(prop.components), captured=captured) / 7
        world[0] = True
        if k < .95 or n in above:
            return x + n.read_world(12, captured=captured) / 5
        boxed.append(n)
        return x + n.read_box("points", r.randrange(2), captured=captured) / 5

    def on() -> object:
        """Whether something shows, by a number, the clock or a tracker."""
        at = r.randrange(0, 40) / 13  # most of them inside a frame
        a, b = r.choice([(time(), at), (at, time()), (time() - at, time() * .5), *[(n.read("value", r.randrange(2)), .5) for n in clocks]])
        return r.choice([a < b, a >= b, (a < b) & (time() > .4), a == b, ~(a < b)])

    def values(prop: str, reads: str = "now") -> tuple:
        if prop == "visible":
            return (on() if r.random() < .5 else float(r.random() < .5),)
        if prop == "opacity" and reads == "now" and r.random() < .5:
            at = r.randrange(0, 40) / 13  # most of them inside a frame
            return (r.choice([where(on(), 0, number()), maximum(0, 1 - abs(time() - at) * 9), .5 * maximum(0, minimum(1, 3 * (time() - at)))]),)
        return tuple(number(reads) for _ in range(SIZES.get(prop) or SIZES_OF_PAINT[prop]))

    def animate(n: N.Node) -> None:
        shape = isinstance(n, N._Path2D)
        takes = PAINTS.get(type(n)) or [p for p in SIZES if shape or p in ("translation", "scale", "opacity", "visible")]
        if painted and isinstance(n, N.Group):
            takes.append("layer_opacity")
        for prop in r.sample(takes, r.randrange(min(4, len(takes) + 1))):
            of = "mixed" if painted else r.choice(["mixed", "mixed", "mixed", "step", "spring"])
            for beat in sorted(r.sample(range(len(beats)), r.randrange(1, len(beats)))):
                during, release = beats[beat], r.random() < .2
                if prop == "visible" or of == "mixed":
                    kind = "tween" if prop == "visible" else r.choice(["tween", "from", "progress", "follow", "additive"])
                    start = values(prop) if kind == "tween" else None
                    if kind in ("tween", "from", "additive"):
                        n.tween(prop, start=start, to=values(prop), during=during, release=release, additive=kind == "additive",
                                rate=r.choice([None, lambda p: p * p]))
                    elif kind == "progress":
                        to = values(prop, "captured")
                        n.progress(prop, lambda p, *now: tuple(a + p * (b - a) for a, b in zip(now, to)), during=during, release=release)
                    else:
                        to = values(prop)
                        n.follow(prop, lambda t: tuple(x + t / 9 for x in to), during=during, release=release)
                elif of == "step":
                    to = values(prop, "captured")
                    n.step(prop, lambda st: tuple(v + (x - v) * st.dt for v, x in zip(st.value, to)), during=during, release=release)
                else:
                    n.spring(prop, target=values(prop, "none"), during=during, stiffness=40., damping=6., release=release)
        if isinstance(n, N.Path) and r.random() < .3:
            n.warp(lambda p, x, y: (x * (1 + p), y + p * x), during=r.choice(beats))

    def paint(n: N.Node) -> N.PaintUse:
        """A gradient of its own. No picture of another node: `pld-ir keys` describes none."""
        stops = [N.GradientStop() for _ in range(r.randrange(1, 4))]
        for stop in stops:
            stop.offset, stop.fill_color, stop.opacity = values("offset"), values("fill_color"), values("opacity")
        p = r.choice([N.LinearGradient, N.RadialGradient])(N.StopList(*stops))
        p.start, p.end = values("start"), values("end")
        n.add(p)
        for m in (*stops, p):
            animate(m)
        return N.PaintUse(p, unit=r.choice(["user", "box"]))

    for i in range(r.randrange(2, 9)):
        parent = r.choice([None, None, *(n for n in nodes if isinstance(n, N.Group) and n not in boxed)])
        above = [parent] if parent is None or parent.parent is None else [parent, parent.parent, parent.parent.parent]
        kind, square = r.choice(["path", "path", "path", "drawn", "group", "curve", "reshaped", "trail"]), [0, 1, 1, 4]
        paths = [n for n in nodes if isinstance(n, N.Path)]
        key = {"key": f"n{i}"} if r.random() < .5 else {}
        if kind == "drawn":
            n = N.ExprPath(square, [(number(), number()) for _ in range(3)], **key)
        elif kind == "group":
            n = N.Group(**key)
        elif kind == "curve":
            a = number()
            n = N.ParametricCurve(lambda t: (t, a * sin(3 * t)), (-1., 1.), **key)
        elif kind == "reshaped" and len(paths) > 1:
            n = N.Path(square, [(r.random() - .5, r.random() - .5) for _ in range(3)], **key)
            source, target = r.sample(paths, 2)
            reshape(s, n, source, *r.choice([(target, r.choice(beats)), (n, r.choice(beats), 1)]))
        elif kind == "trail":
            holder = N.Tracker()
            n = N.StepTrail(holder, holder, keep=r.choice([0, 5]))
            holder.step("value", lambda st: (st.value[0] + st.dt, sin(3 * st.elapsed)), during=r.choice(beats))
        else:
            n = N.Path(square, [(r.random() - .5, r.random() - .5) for _ in range(3)], **key)
        if not isinstance(n, N.Group):
            n.fill_opacity, n.stroke_width = (r.random(), .05) if kind != "trail" else (0., .05)
        for prop in r.sample(["translation", "opacity", "scale", "visible"], r.randrange(4)):
            setattr(n, prop, values(prop))
        (s if parent is None else parent).add(n)
        if kind != "trail":
            animate(n)
        if painted and kind in ("path", "drawn", "curve"):
            if r.random() < .6:
                n.fill_paint = paint(n)
            if r.random() < .2:
                n.stroke_paint = paint(n)
            n.blend = r.choice([0, 0, 1, 2])
        # Under one that has faded away a clip is still described, though nothing shows by it.
        if painted and kind == "group" and not any("opacity" in m.stated_properties() or m.clips("opacity") for m in (n, *above) if m):
            for part in (1, 2):
                if r.random() < .3:
                    n.add(cut := N.Path(square, [(r.random() - .5, r.random() - .5) for _ in range(3)]))
                    cut.group_part, cut.fill_opacity = part, 1.
                    animate(cut)
        if (parent is not None or not isinstance(n, N.Group)) and slant.random() < .3:  # not the view group, which keeps one size
            n.skew = (slant.uniform(-1, 1), 0., 0.)
            if slant.random() < .5:
                n.tween("skew", to=(slant.uniform(-1, 1), 0., 0.), during=slant.choice(beats))
        # Drawn beside some that came before, but for those outside a clip or a mask it lies in, which it can't leave.
        cuts = [a for a in above if a and any(c.group_part for c in a.children)]
        if (others := [o for o in nodes if o not in above and all(holds(a, o) for a in cuts)]) and slant.random() < .4:
            places = [0, *(n.beside(o, behind=slant.random() < .5) for o in slant.sample(others, min(2, len(others))))]
            n.paint_order = slant.choice(places)
            if slant.random() < .5:
                turn = slant.uniform(0, .5), slant.choice(places), slant.choice(places)
                n.follow("paint_order", lambda t: where(t < turn[0], *turn[1:]), during=slant.choice(beats))
        # What draws only a fill or only a stroke until, or after, a change of the other; and what holds a drawing of its own.
        if isinstance(n, N._Path2D) and not isinstance(n, N.StepTrail) and whole.random() < .4:
            bare = whole.choice([p for p in (N.Path.fill_opacity, N.Path.stroke_opacity, N.Path.stroke_width) if not n.clips(p.name)])
            setattr(n, bare.name, 0.)
            if whole.random() < .7:
                n.tween(bare.name, start=whole.choice([0., .02]), to=whole.choice([0., .04]), during=whole.choice(beats),
                        release=whole.random() < .5)
            if whole.random() < .3:
                n.add(inner := N.Path(square, [(whole.random() - .5, whole.random() - .5) for _ in range(3)]))
                inner.fill_opacity, inner.visible = .5, time() < whole.uniform(0, 3)
        if isinstance(n, N.Group) and whole.random() < .3:
            n.isolate = True
        if isinstance(n, N.ParametricCurve):
            if whole.random() < .3:  # past the view
                n.scale = (20., 20., 1.)
            if whole.random() < .3:
                n.warp(lambda p, x, y: (x * (1 + p), y + p * x), during=whole.choice(beats), release=whole.random() < .5)
        for g in [n, *(c for c in n.children if c.group_part)] if isinstance(n, N.Group) and any(c.group_part for c in n.children) else ():
            if not g.clips("opacity") and "opacity" not in g.stated_properties() and whole.random() < .3:
                g.tween("opacity", start=whole.choice([0., 1.]), to=whole.choice([0., 1.]), during=whole.choice(beats))
        nodes.append(n)
    view = next((n for n in nodes if isinstance(n, N.Group) and n.parent is s.root), None)
    if view is not None and not world[0]:
        s.view_group = view
        view.add(plane := N.LatticeLines(step=(.5, .5), first=(-4, -4), last=(4, 4), domain_min=(-4, -4), domain_max=(4, 4),
                                         follows_view=r.random() < .5, ratios=(2, 5)))
        plane.stroke_width = .02
    return s


def keys(wire: bytes, folder: Path, *frames: str) -> list | str:
    """The frame keys of `wire`'s package, with one instant a frame and with four, or why it was refused."""
    (folder / "s.wire").write_bytes(wire)
    p = subprocess.run([str(PLD_IR), "build", str(folder / "s.wire"), "-o", str(folder / "s.pldn")], capture_output=True, text=True)
    if p.returncode:
        return p.stdout + p.stderr
    each = []
    for steps in ("1", "4"):
        p = subprocess.run([str(PLD_IR), "keys", str(folder / "s.pldn"), "--steps", steps, *frames], capture_output=True, text=True)
        if p.returncode:
            return p.stderr
        each.append([json.loads(line)["frame_key"] for line in p.stdout.splitlines()])
    return list(zip(*each, strict=True))


def wrong(s: Scene, folder: Path, some: int | None = None) -> list | str:
    """The frames of `s` whose own wire has another key, all or six chosen by `some`, or why the scene is refused."""
    whole = s.to_wire()
    want = keys(whole, folder)
    if isinstance(want, str):
        return want
    frames = range(len(want)) if some is None else random.Random(some).sample(range(len(want)), min(6, len(want)))
    out = []
    for f in frames:
        got = keys(s.to_wire(at=Fraction(f, 10)), folder, "--frames", f"{f}:{f + 1}")
        if got != [want[f]]:
            out.append((f, got))
    assert s.to_wire() == whole
    return out


pytestmark = pytest.mark.skipif(not PLD_IR.exists(), reason="no pld-ir built")


@pytest.mark.parametrize("seed", range(30))
def test_a_frame_by_itself_is_the_whole_scenes(seed, tmp_path) -> None:
    got = wrong(scene(seed), tmp_path, seed)
    assert isinstance(got, str) or got == []


@pytest.mark.parametrize("seed", range(60))
def test_a_frame_of_paints_and_groups_by_itself_is_the_whole_scenes(seed, tmp_path) -> None:
    got = wrong(scene(seed, painted=True), tmp_path, seed)
    if isinstance(got, str):
        pytest.skip(got[:200])
    assert got == []


def timed(s: Scene, seed: int) -> Scene:
    """Gives some of what `s` holds time of its own."""
    r = random.Random(seed)
    nodes = [n for n in every(s.root) if n is not s.root]
    clock = N.Tracker()
    s.add(clock)
    beats = [iv for iv in s.intervals() if not iv.children]
    clock.tween("value", start=(0., 1.), to=(1., 0.), during=r.choice(beats))
    for n in r.sample(nodes, min(len(nodes), r.randrange(1, 4))):
        late, pace, hold = r.randrange(-9, 10) / 10, r.choice([.3, .5, 1, 2, -1]), r.randrange(2, 5)
        if (how := r.random()) < .7:
            n.shown_frame = r.choice([lambda k: hold * floor(k / hold), lambda k: k - k % hold + 1, 3, lambda k: 9 - k])
        if how > .4:
            n.own_time = r.choice([lambda t: t - late, lambda t: t * pace + late, lambda t: t % (hold / 4), .35, lambda t: t * t,
                                   lambda t: 2 * clock.read("value"), lambda t: t + clock.read("value", 1) / 3])
    return s


def every(n: N.Node) -> list:
    return [n, *(m for c in n.children for m in every(c))]


@pytest.mark.parametrize("seed", range(150))
def test_a_frame_of_things_with_time_of_their_own_by_itself_is_the_whole_scenes(seed, tmp_path) -> None:
    got = wrong(timed(scene(seed, painted=seed % 2 == 1), seed), tmp_path, seed)
    if isinstance(got, str):
        pytest.skip(got[:300])
    assert got == []


@pytest.mark.parametrize("seed", range(40))
def test_a_frame_with_counting_numbers_by_itself_is_the_whole_scenes(seed, tmp_path) -> None:
    """Trackers worked out at a frame's opening, in times of every kind and out of them: the wire holds them together
    (`_Emitter`)."""
    s, r = timed(scene(seed), seed), random.Random(seed)
    places = [n for n in every(s.root) if type(n) is N.Group]
    beats = [iv for iv in s.intervals() if not iv.children]
    for k in range(5):
        clock, shown, reader = N.Tracker(), N.Tracker(), N.Path([0, 1], [(0., 0.), (1., 0.)])
        clock.tween("value", start=(0., 0.), to=(9., 0.), during=r.choice(beats))
        shown.value, shown.at_opening = (floor(clock.read("value")), 0.), True
        reader.stroke_opacity, reader.stroke_width, reader.translation = 1, .1, (shown.read("value"), k, 0.)
        for n in (clock, shown, reader):
            r.choice(places).add(n)
    got = wrong(s, tmp_path, seed)
    if isinstance(got, str):
        pytest.skip(got[:300])
    assert got == []


def _captured(s, first, second, third, a, b) -> None:
    """What a clip took at its start, from a change that another has since replaced."""
    a.tween("opacity", start=1., to=.3, during=first)
    b.progress("translation", lambda p, x, y, z: (x + p * a.read("opacity", captured=True), y, z),
               during=s.timeline.children[1])
    a.tween("opacity", start=.9, to=1., during=third)


def _hidden(s, first, second, third, a, b) -> None:
    """What is off the screen is read all the same, from its own place in the tree."""
    group = N.Group()
    s.add(group)
    group.add(dot := N.Path([0, 1], [(0., 0.), (1., 0.)]))
    group.visible = False
    group.tween("translation", start=(0., 0., 0.), to=(1., 2., 0.), during=first)
    dot.tween("scale", to=(3., 3., 1.), during=second)
    b.translation = (group.read_box("points", 3), 0., 0.)


def _off(s, first, second, third, a, b) -> None:
    """What was read before it went off the screen is off it still: by a clock, and by a change."""
    s.add(away := N.Group(clock := N.Tracker()), c := N.Path([0, 1], [(0., 0.), (1., 0.)]))
    away.visible = False
    clock.follow("value", lambda t: (t, 1), during=third, release=True)
    a.visible = clock.read("value", 1) < .5
    c.tween("visible", start=0., to=0., during=third)
    for x in (a, c):
        x.tween("opacity", start=1., to=.3, during=first)
    b.progress("translation", lambda p, x, y, z: (x + p * a.read("opacity", captured=True),
                                                  y + p * c.read("opacity", captured=True), z),
               during=s.timeline.children[1])


def _reshaped(s, first, second, third, a, b) -> None:
    """A change of shape takes its ends where it begins, each where it and what draws it are then, and its own drawing
    as that is where it ends."""
    for x in (a, b):
        for i, during in enumerate((first, second, third)):
            x.tween("scale", start=(1., 1., 1.), to=(2. + i, 1., 1.), during=during)
    for during, moves in ((third, second), (s.timeline.children[1], third)):
        s.add(group := N.Group())
        group.tween("scale", start=(1., 1., 1.), to=(.5, 1., 1.), during=moves)
        for own in (False, True):
            group.add(n := N.Path([0, 1, 1, 4], [(0., 0.), (2., 0.), (0., 2.)]))
            n.fill_opacity = .5
            reshape(s, n, a, *((n, during, 1) if own else (b, during)))


def _lit(s, first, second, third, a, b) -> None:
    """A light has no opacity: it shines from a group that has faded, and not from one that is off."""
    s.add(camera := N.Camera(), N.Surface(lambda u, v: (u - .5, 0., v - .5), samples=(3, 3)))
    camera.translation = (0., -3., 0.)
    for off in (False, True):
        s.add(group := N.Group(N.Group(N.Light()), N.Path([0, 1], [(0., 0.), (1., 0.)])))
        group.tween("opacity", start=1., to=0., during=first)
        if off:
            group.children[0].tween("visible", start=1., to=0., during=second)


def _ranged(s, first, second, third, a, b) -> None:
    """A surface's colours run over the range its number has in every frame that shows it, whatever else is on."""
    def sheet(size) -> N.Surface:
        return N.Surface(lambda u, v: (u, v, size * u * v), samples=(5, 5),
                         color_by=N.ColorBy("z", (((0., 0., 1.), 0.), ((1., .5, 0.), 1.))))

    s.add(camera := N.Camera(), grown := N.Tracker(), shown := N.Group())
    camera.translation = (.5, .5, 5.)
    grown.tween("value", start=(0., 0.), to=(1., 0.), during=first)
    grown.tween("value", start=(0., 0.), to=(3., 0.), during=third)
    shown.tween("opacity", start=1., to=0., during=second)
    shown.tween("opacity", start=0., to=1., during=third)
    shown.add(sheet(grown.read("value", 0)))
    for k in range(9):  # off all through
        s.add(other := sheet(time() * k))
        other.visible = False


def _shared(s, first, second, third, a, b) -> None:
    """A surface's function is one function, though one that is off, written before it, shares a part of it and reads
    what it does not."""
    s.add(camera := N.Camera(), low := N.Tracker(), high := N.Tracker())
    camera.translation = (.5, .5, 5.)
    for x, during in ((low, second), (high, first)):
        x.tween("value", start=(0., 0.), to=(1., 0.), during=during)
    lean, rise = low.read("value", 0), high.read("value", 0)
    shared = 2 * rise
    s.add(other := N.Surface(lambda u, v: (u * shared, v * lean, 0.), samples=(3, 3)))
    other.visible = False
    s.add(N.Surface(lambda u, v: (u + 1, v * rise, u * v * shared), samples=(3, 3)))


def _at_its_end(s, first, second, third, a, b) -> None:
    """A tween to .3 holds .30000000000000004 where it came from 1."""
    s.add(clock := N.Tracker())
    clock.tween("value", start=(1., 0.), to=(.3, 0.), during=first)
    a.visible = clock.read("value", 0) > .3
    b.visible = clock.read("value", 1) > 0


def _masked(s, first, second, third, a, b) -> None:
    """A group with a mask blends among itself alone, though the mask is off and the frame needs nothing of it."""
    s.add(group := N.Group())
    group.add(c := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)]), mask := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)]))
    c.fill_opacity, c.blend, mask.fill_opacity, mask.group_part = 1., N.fb.BlendMode.Multiply, 1., N.fb.Part.Mask
    mask.tween("visible", start=0., to=0., during=second)


def _blended_later(s, first, second, third, a, b) -> None:
    """A group that isolates says so where something in it, or what may stand beside something in it, blends at any time."""
    s.add(group := N.Group(shown := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)]), off := N.Path([0, 1], [(0., 0.), (1., 0.)])))
    group.isolate, shown.fill_opacity, off.blend = True, 1., N.fb.BlendMode.Multiply
    off.tween("visible", start=0., to=0., during=first)
    off.tween("visible", start=1., to=1., during=third)
    s.add(other := N.Group(beside := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)])))
    other.tween("layer_opacity", start=1., to=.5, during=second)
    b.blend, b.paint_order, beside.fill_opacity = N.fb.BlendMode.Screen, b.beside(beside), 1.
    b.tween("visible", start=0., to=0., during=first)


def _one_draw(s, first, second, third, a, b) -> None:
    """What blends is one draw with a mode, or a group with one where it may ever draw more: a stroke, or what it holds."""
    a.blend = b.blend = N.fb.BlendMode.Screen
    a.opacity = b.opacity = .5
    a.stroke_width = b.stroke_width = 0.
    a.tween("stroke_width", to=.1, during=third)
    b.add(held := N.Path([0, 1], [(0., 0.), (1., 0.)]))
    held.visible = False


def _curves(s, first, second, third, a, b) -> None:
    """A curve is cut to the view where it is never filled, and is in lines where it is ever warped."""
    for k in range(3):
        s.add(curve := N.ParametricCurve(lambda t: (t, sin(3 * t)), (-60., 60.)))
        if k == 1:
            curve.tween("fill_opacity", start=0., to=.5, during=third)
        elif k == 2:
            curve.warp(lambda p, x, y: (x, y + p), during=third)


def _glass(s, first, second, third, a, b) -> None:
    """A sheet that is never opaque is glass, all through the scene; one that turns opaque, or whose group does, only fades."""
    s.add(camera := N.Camera())
    camera.translation = (.5, .5, 5.)
    for _ in range(9):  # enough that is off for the frame to be written by itself
        s.add(off := N.Group())
        off.visible = False
    for k in range(3):
        s.add(group := N.Group(sheet := N.Surface(lambda u, v: (u, v, 0.), samples=(3, 3))))
        sheet.opacity = .5
        if k == 1:
            sheet.tween("opacity", to=1., during=third)
        elif k == 2:
            sheet.opacity, group.opacity = 1., .5
            group.tween("opacity", to=1., during=third)


def _cut(s, first, second, third, a, b) -> None:
    """A clip cuts its group and a mask hides it when they have faded away, and a fade of the group reaches neither."""
    for k, part in enumerate((N.fb.Part.Clip, N.fb.Part.Mask)):
        for faded in ("the part", "the group"):
            s.add(group := N.Group(shown := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)]),
                                   cut := N.Path([0, 1, 1, 4], [(0., 0.), (.5, 0.), (0., .5)])))
            shown.fill_opacity, cut.fill_opacity, cut.group_part, group.translation = 1., 1., part, (2. * k - 3, 1., 0.)
            (cut if faded == "the part" else group).tween("opacity", start=0., to=0., during=first)


def _in_a_row(s, first, second, third, a, b) -> None:
    """More nodes than Python calls deep, each reading the one before."""
    before = a
    for _ in range(400):
        s.add(n := N.Group())
        n.opacity = before.read("opacity") * .99
        before = n
    b.opacity = before.read("opacity")


def _late(s, first, second, third, a, b) -> None:
    """What isn't there yet, or no more, by the scene's time, and is by its own; and what reads it from outside."""
    s.add(late := N.Group(dot := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)])))
    late.own_time = lambda t: t - .5
    dot.fill_opacity = 1.
    dot.tween("visible", start=0., to=1., during=first)
    dot.tween("translation", start=(0., 0., 0.), to=(2., 0., 0.), during=first)
    dot.tween("visible", start=1., to=0., during=second)
    dot.tween("translation", start=(2., 0., 0.), to=(5., 1., 0.), during=third)
    a.translation = (dot.read("translation", 0), 0., 0.)
    b.translation = (dot.read_world(3), 1., 0.)


def _held(s, first, second, third, a, b) -> None:
    """A face on ones in a body on threes that comes round, and what each reads outside."""
    s.add(clock := N.Tracker(), body := N.Group(face := N.Group(dot := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)]))))
    dot.fill_opacity = 1.
    clock.tween("value", start=(0., 0.), to=(1., 0.), during=second)
    body.shown_frame, body.own_time = (lambda k: 3 * floor(k / 3)), (lambda t: t % .5)
    face.shown_frame = lambda k: k
    body.translation = (clock.read("value"), time(), 0.)
    face.translation = (clock.read("value"), a.read("translation", 1), 0.)
    a.tween("translation", start=(0., 0., 0.), to=(0., 3., 0.), during=first)


def small(made) -> Scene:
    s = Scene(fps=10)
    beats = [s.beat(.4) for _ in range(3)]
    s.timeline = s.seq(beats[0], s.seq(*beats[1:]))
    pair = [N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)]) for _ in range(2)]
    s.add(*pair)
    for x in pair:
        x.fill_opacity = 1.
    made(s, *beats, *pair)
    return s


def _carried_in_light(s, first, second, third, *_) -> None:
    """A solid with time of its own, in a group that moves by the scene's: the light it sends on is measured from all of that."""
    solid = lambda **kw: N.Surface(lambda u, v: (u - .5, v - .5, .5 + u * v), **kw)
    s.add(eye := N.Camera(), solid(), carrier := N.Group(late := N.Group(solid())), *(off := [N.Tracker() for _ in range(12)]))
    eye.translation = (0., 0., 6.)
    late.own_time = lambda t: t * .5
    carrier.tween("translation", start=(0., 0., 1.), to=(1., 0., 1.), during=third)
    for n in off:
        n.tween("value", start=(0., 0.), to=(1., 0.), during=first)


@pytest.mark.parametrize("made", [_carried_in_light, _captured, _hidden, _off, _reshaped, _lit, _ranged, _shared, _at_its_end, _masked, _blended_later, _one_draw,
                                  _curves, _glass, _cut, _in_a_row, _late, _held])
def test_what_a_frame_takes_from_elsewhere(made, tmp_path) -> None:
    assert wrong(small(made), tmp_path) == []


def _lamps(s, first, second, third) -> None:
    """Light in a layer that is late and slow, in a group that moves: from a lamp outside that moves and dims, and from one in
    the layer, by lights that change."""
    square = [0, 1, 1, 1, 4], [(-1., -1.), (1., -1.), (1., 1.), (-1., 1.)]
    s.add(torch := N.Group(far := N.FormLamp()), carrier := N.Group(late := N.Group(near := N.FormLamp(), dot := N.Path(*square))))
    late.own_time = lambda t: t * .6 - .3
    for g, during in ((torch, first), (carrier, second)):
        g.tween("translation", start=(0., 0., 0.), to=(3., 1., 0.), during=during)
        g.tween("translation", start=(3., 1., 0.), to=(-2., 1., 0.), during=third)
    far.translation, near.translation = (0., 1., 2.), (1., 0., 1.)
    far.tween("gain", start=1., to=.4, during=second)
    near.tween("translation", start=(1., 0., 1.), to=(-1., 0., 1.), during=first)
    lights = []
    for lamp in (far, near):
        near_end, far_end = N.GradientStop(), N.GradientStop()
        near_end.offset, near_end.fill_color, far_end.offset, far_end.opacity = 0., (1., 1., 0.), 1., 0.
        far_end.tween("offset", start=1., to=.6, during=first)
        lights.append(light := N.FormLight(lamp, N.StopList(near_end, far_end)))
        light.softness = .2
        light.tween("at", start=0., to=.5, during=second)
    form = N.Form([N.FormPiece("capsule", (0, 0))], [(0., 0., 0., 1. + time() / 9)])
    s.add(form, paint := N.FormPaint(form, *lights))
    paint.fill_color = (.2, .3, .9)
    dot.fill_opacity, dot.fill_paint = 1., N.PaintUse(paint)


def _soft(s, first, second, third) -> None:
    """A layer that is late, whose shapes end in one soft edge that stands outside: its width, its places, a colour of it and its
    grain change there, each by a clip or a value."""
    s.add(clock := N.Tracker(), late := N.Group(dot := N.Path([0, 1, 1, 4], [(0., 0.), (1., 0.), (0., 1.)])))
    late.own_time = lambda t: t - .3
    clock.tween("value", start=(0., 0.), to=(1., 0.), during=second)
    rim, end = N.GradientStop(), N.GradientStop()
    rim.offset, rim.fill_color, end.offset, end.opacity = 0., (1., 1., 0.), 1., 0.
    rim.tween("fill_color", start=(1., 1., 0.), to=(1., 0., 0.), during=third)
    here, there = N.EdgePlace(), N.EdgePlace()
    here.soft, there.soft, there.translation = .1, 1., (clock.read("value"), 0., 0.)
    here.tween("translation", start=(0., 0., 0.), to=(1., 1., 0.), during=first)
    s.add(edge := N.Edge(here, there, N.StopList(rim, end)), picture := N.ImagePaint(np.full((2, 2, 4), 200, np.uint8)))
    edge.grain, edge.strength = N.PaintUse(picture, None, "user"), time() / 9
    edge.tween("soft", start=.1, to=.6, during=second)
    dot.fill_opacity, dot.edge = 1., edge


def _copied(s, first, second, third) -> None:
    """Copies in a layer that is late, for the rows of a table outside whose sizes follow a value and whose places the time."""
    s.add(size := N.Tracker(), rows := Table(3), late := N.Group(copies := Copies(rows, rock := N.Surface(
        positions=[[0, 0, 0], [1, 0, 0], [0, 1, 0]], indices=[[0, 1, 2]]), place="at", size="big")), N.Camera())
    size.tween("value", start=(1., 0.), to=(3., 0.), during=second)
    rows.formula("at", (rows.row() * time(), 0., 0.), "place")
    rows.formula("big", size.read("value") + rows.row())
    late.own_time = lambda t: t - .3
    copies.tween("translation", start=(0., 0., 0.), to=(2., 0., 0.), during=third)
    rock.tween("base_color", start=(1., 0., 0.), to=(0., 0., 1.), during=first)


@pytest.mark.parametrize("made", [_lamps, _soft, _copied])
@pytest.mark.skipif(not PLD_SCENE.exists(), reason="no pld-scene built")
def test_a_layer_has_what_no_snapshot_holds_as_that_was_at_its_own_time(made, tmp_path) -> None:
    """Light on a form, a soft edge, copies: by the digest of what the frame program describes."""
    s = Scene(fps=10)
    beats = [s.beat(.4) for _ in range(3)]
    s.timeline = s.seq(beats[0], s.seq(*beats[1:]))
    made(s, *beats)

    def shown(wire: bytes, *frames: str) -> list:
        (tmp_path / "s.wire").write_bytes(wire)
        subprocess.run([str(PLD_IR), "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], check=True, capture_output=True)
        told = subprocess.run([str(PLD_SCENE), "keys", str(tmp_path / "s.pldn"), "--steps", "4", *frames], check=True, capture_output=True, text=True)
        return [line.split()[1] for line in told.stdout.splitlines()]

    whole = shown(s.to_wire())
    assert "refused" not in whole and len(set(whole)) > 8
    assert [f for f, want in enumerate(whole) if shown(s.to_wire(at=Fraction(f, 10)), "--frames", f"{f}:{f + 1}") != [want]] == []
