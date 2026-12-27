"""Lamps edited every way and in any order, held against the same edits done to numbers: before the first play, at a line after a
play and in plays, alone and in groups, some lit drawings by, some lamps not on the scene yet."""

from __future__ import annotations

import copy
import math
from fractions import Fraction
from types import SimpleNamespace as Of

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core import lighting
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear

from .test_lamp import ONE, Film, close

FPS, UP = 4, np.array((0., 0., 1.))
GROUPS = [{}, {"g": "panel ball"}, {"g": "panel sun"}, {"g": "panel ball", "all": "g sun"}, {"g": "sun"}]


def unit(v) -> np.ndarray:
    return np.asarray(v, float) / np.linalg.norm(v)


def turn(angle: float, axis) -> np.ndarray:
    x, y, z = unit(axis)
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + math.sin(angle) * K + (1 - math.cos(angle)) * K @ K


def larger(M) -> float:
    return math.sqrt((M ** 2).sum() / 3)


class Story:
    """A film of a panel and a sun, a ball and a block, and beside it what each is in numbers: where (`at`), what its own turn and
    size have come to (`M`), its `sides` and its direction (`way`, None on the way to another), what it is aimed at."""

    def __init__(self, seed: int):
        rng = self.rng = np.random.default_rng(seed)
        self.log, self.seen, self.frame, self.moved, self.lit = [], [], 0, False, None
        self.lost = set()  # whose place no line of the script can tell
        self.look = np.array((.2, .1, .0)), 14., float(rng.uniform(-3, 3)), float(rng.uniform(.5, 1.))
        ball, block = P.Sphere(radius=.2), P.Box(1, 1, .5)
        now = self.now = {"ball": Of(at=self.some()), "block": Of(at=self.some(1.), M=np.eye(3))}
        ball.move_to(now["ball"].at), block.move_to(now["block"].at)
        at, sides, way, much = self.some() + (0, 0, 7), rng.uniform(.3, 2, 2), self.some(), rng.uniform(.5, 3, 2)
        aim = None if rng.random() < .5 else tuple(self.some())
        units = str(rng.choice(["", "power", "illuminance"])), str(rng.choice(["", "illuminance"]))
        made = [round(float(rng.uniform(100, 900) if unit == "power" else rng.uniform(1, 9)), 2) if unit else ONE for unit in units]
        words = [{unit: v} if unit else {} for unit, v in zip(units, made)]
        self.log.append(f"panel in {words[0]}, sun in {words[1]}")
        self.of = {"panel": P.Lamp(tuple(at), size=tuple(sides), aim=aim or ball, strength=much[0], key="panel", **words[0]),
                   "sun": P.Lamp(direction=tuple(way), strength=much[1], key="sun", **words[1]), "ball": ball, "block": block}
        now["panel"] = Of(at=at, M=np.eye(3), sides=sides, aim=aim or "ball", much=much[0], unit=units[0], made=made[0], parts={}, on=False)
        now["sun"] = Of(at=np.zeros(3), M=np.eye(3), way=way, much=much[1], unit=units[1], made=made[1], parts={}, on=False)
        self.held = {name: (name,) for name in self.of}
        for name, inside in GROUPS[rng.integers(len(GROUPS))].items():
            self.of[name] = P.Group(*map(self.of.get, inside.split()))
            self.held[name] = tuple(x for k in inside.split() for x in self.held[k])
        grouped = {x for g in ("g", "all") for x in self.held.get(g, ())}
        self.off = ["panel", "sun"]
        for _ in range(rng.integers(0, 4)):
            self.edit()
        at, far, a, e = self.look
        s = self.scene = P.Scene(fps=FPS, camera=P.Camera(look_at=tuple(at), distance=far, azimuth=a, elevation=e))
        self.off = [k for k in self.off if k not in grouped and rng.random() < .35]
        s.add(*(x for k, x in self.of.items() if k not in self.off))
        on = [k for k in ("panel", "sun") if k not in self.off]
        for k in on:
            self.comes_on(k)
        if on and rng.random() < .4:
            self.lit = str(rng.choice(on))
            self.log.append(f"fox.set_light({self.lit})")
            s.add(P.Circle(.5, color=P.RED, fill_opacity=1).fix_in_frame().set_light(self.of[self.lit]))
        self.wait()
        for _ in range(rng.integers(3, 6)):
            self.step()

    def some(self, by: float = 2.) -> np.ndarray:
        return self.rng.uniform(-by, by, 3).round(3)

    # -- the film ----------------------------------------------------------------------------------------------------------
    def keep(self, frame: int, now) -> None:
        self.seen.append((frame, copy.deepcopy(now), self.eye()))

    def wait(self) -> None:
        self.keep(self.frame, self.now)
        self.scene.wait(1 / FPS)
        self.frame += 1

    def eye(self) -> tuple:
        """Where the camera is, and its right, its up and its back."""
        at, far, a, e = self.look
        back = np.array((math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), math.sin(e)))
        right = np.array((-math.sin(a), math.cos(a), 0.))
        return at + far * back, right, np.cross(back, right), back

    def comes_on(self, name: str) -> None:
        o = self.now[name]
        o.on = True
        if name == "panel":
            w, h = self.size(o)
            o.lumens = math.pi * w * h / lighting.on_the_axis(w, h, np.linalg.norm(o.at - self.aim(o, self.now)))

    def step(self) -> None:
        do = self.rng.random()
        if self.off and do < .4:
            name = self.off.pop()
            self.log.append(f"scene.add({name})")
            self.comes_on(name)
            self.scene.add(self.of[name])
        elif do < .5:
            a, b = self.rng.uniform(-.3, .3, 2).round(3).tolist()
            self.log.append(f"play camera.animate.orbit({a}, {b})")
            self.scene.play(self.scene.camera.animate(run_time=.5).orbit(a, b))
            at, far, x, y = self.look
            self.look, self.moved = (at, far, x + a, y + b), True
            self.frame += 2
        elif do < .7:
            self.edit()
        else:
            self.play()
        self.wait()

    # -- its edits ---------------------------------------------------------------------------------------------------------
    @staticmethod
    def size(o) -> np.ndarray:
        return o.sides * larger(o.M)

    @staticmethod
    def aim(o, now) -> np.ndarray:
        return now["ball"].at if isinstance(o.aim, str) else np.asarray(o.aim, float)

    def pick(self, name: str, first: bool = True, played: bool = False) -> tuple:
        """An edit of the thing `name`: its words, the call, and what a share of it does to the numbers, `start` being those that the
        play began with; None where the script is asked afterwards. `first`: of its chain."""
        rng, held = self.rng, self.held[name]
        single = held[0] if len(held) == 1 else None
        lost = any(k in self.lost for k in held)
        do = str(rng.choice(["shift", "scale", "rotate"] if name == "block" else [
            "shift", "scale", "rotate", "flip", "stretch", *["arrange"] * (single is None and first and not lost), *["move_to"] * (not lost),
            *["set", "strength", "part", "unit", "mirror_in"] * 2 * (name in ("panel", "sun")), *["aim", "aim_at"] * (name == "panel")]))
        if do == "mirror_in" and (played or name not in self.off):
            self.lost.add(name)
        v = tuple(self.some().tolist())
        first = first and not lost
        about = tuple(self.some().tolist()) if rng.random() < .5 or name == "panel" or not first else None
        words = {} if about is None else {"about_point": about}
        middle = np.asarray(self.of[name].get_center(), float) if first else None
        centre = middle if about is None else np.array(about)

        def by(A, b=lambda s: 0.):
            """The map `x -> A(s) x + b(s)`."""
            def does(now, s=1., start=None):
                for o in (now[k] for k in held):
                    o.at = A(s) @ o.at + b(s)
                    if hasattr(o, "M"):
                        o.M = A(s) @ o.M
                    if getattr(o, "way", None) is not None:
                        o.way = A(s) @ o.way
            return does

        def around(A):
            return by(A, lambda s: centre - A(s) @ centre)

        def said(now, s=1., start=None):
            o = now[name]
            if do == "strength":
                o.much += s * (much - o.much)
            elif do == "part":
                o.parts[part] = o.parts.get(part, 1.) + s * (much - o.parts.get(part, 1.))
            elif do == "unit":
                o.unit, o.made = told, o.made + s * (made - o.made)
            elif name == "sun":
                o.way = np.array(v) if s == 1. else None
            else:
                o.sides = o.sides + s * (np.array(sides) / larger(o.M) - o.sides)

        def aimed(now, s=1., start=None):
            o = now[name]
            if do == "aim_at" and not played:
                o.aim = "ball"
                return
            to = start["ball"].at if do == "aim_at" else np.array(v)
            o.aim = self.aim(o, now) + s * (to - self.aim(o, now))

        def seen(now, s=1., start=None):
            o, on = now[name], (start or now)["block"]
            spot = on.at + (0, 0, .25 * larger(on.M))  # the middle of its top
            to_eye = unit(self.eye()[0] - spot)
            way = 2 * to_eye[2] * UP - to_eye
            if name == "sun":
                o.way = way if s == 1. else None
                return
            end = spot + (np.linalg.norm(o.at - spot) if far is None else far) * way
            o.at, o.aim = o.at + s * (end - o.at), self.aim(o, now) + s * (spot - self.aim(o, now))

        if do == "move_to" and (first or single):
            return f"move_to({v})", lambda x: x.move_to(v), lambda now, s=1., start=None: by(
                lambda s: np.eye(3), lambda s: s * (np.array(v) - (now[single].at if single else middle)))(now, s)
        if do in ("shift", "move_to"):
            return f"shift({v})", lambda x: x.shift(v), by(lambda s: np.eye(3), lambda s: s * np.array(v))
        if do == "scale":
            k = round(float(rng.uniform(.5, 1.7)), 3) * (-1 if rng.random() < .1 and not {"ball", "block"} & {*held} else 1)
            return f"scale({k}, {words})", lambda x: x.scale(k, **words), around(lambda s: (1 + s * (k - 1)) * np.eye(3))
        if do in ("rotate", "flip"):
            axis = (0., 0., 1.) if rng.random() < .3 or name == "block" else v
            if do == "flip":
                return f"flip({axis}, {words})", lambda x: x.flip(np.array(axis), **words), around(lambda s: turn(s * math.pi, axis))
            angle = round(float(rng.uniform(-2, 2)), 3)
            return f"rotate({angle}, {axis}, {words})", lambda x: x.rotate(angle, axis=np.array(axis), **words), around(lambda s: turn(s * angle, axis))
        if do == "stretch":
            k, dim = round(float(rng.uniform(.5, 1.7)), 3), int(rng.integers(3))
            return f"stretch({k}, {dim}, {words})", lambda x: x.stretch(k, dim, **words), around(
                lambda s: np.diag([1 + s * (k - 1) if i == dim else 1. for i in range(3)]))
        if do == "arrange":
            return "arrange()", lambda x: x.arrange(P.RIGHT, buff=.5), None
        if do == "part":
            part, much = str(rng.choice(["specular", "diffuse"])), 0. if rng.random() < .3 else round(float(rng.uniform(.2, 2)), 3)
            return f"set({part}={much})", lambda x: x.set(**{part: much}), said
        if do == "strength":
            much = 0. if rng.random() < .2 else round(float(rng.uniform(.5, 3)), 3)
            return f"set(strength={much})", lambda x: x.set(strength=much), said
        if do == "unit":  # which stays what it is once the film holds the lamp
            told = self.now[name].unit if name not in self.off else str(rng.choice(["power", "illuminance"][name == "sun":]))
            made = round(float(rng.uniform(100, 900) if told == "power" else rng.uniform(1, 9)), 2) if told else ONE
            return f"set({told}={made})", lambda x: x.set(**{told: made} if told else {}), said
        if do == "set":
            sides = tuple(rng.uniform(.3, 2, 2).round(3).tolist())
            word, value = ("direction", v) if name == "sun" else ("size", sides)
            if not played and rng.random() < .5:
                return f"{word} = {value}", lambda x: setattr(x, word, value), said
            return f"set({word}={value})", lambda x: x.set(**{word: value}), said
        if do == "aim":
            return f"aim_at({v})", lambda x: x.aim_at(v), aimed
        if do == "aim_at":
            return "aim_at(ball)", lambda x: x.aim_at(self.of["ball"]), aimed
        block, far = self.of["block"], None if name == "sun" or rng.random() < .5 else 3.
        top, more = tuple(np.asarray(block.get_zenith(), float).tolist()), {} if far is None else {"distance": far}
        return f"mirror_in(block, at={top}, {more})", lambda x: x.mirror_in(block, at=top, **more), seen

    def fine(self, now) -> bool:
        """Whether the panel stands away from what it is aimed at, and all is of some size and near."""
        p = now["panel"]
        return np.linalg.norm(p.at - self.aim(p, now)) > .4 and .05 < self.size(p).min() and self.size(p).max() < 12 and \
            np.linalg.norm(now["sun"].way) > .05 and all(np.abs(o.at).max() < 30 for o in now.values())

    def arranged(self, name: str) -> None:
        for k in self.held[name]:
            self.now[k].at = np.asarray(self.of[k].get_center(), float)

    def edit(self) -> None:
        """A line of its own."""
        name = str(self.rng.choice(list(self.of)))
        said, call, does = self.pick(name)
        now = copy.deepcopy(self.now)
        if does is not None:
            does(now, 1., self.now)
        if not self.fine(now) or "mirror_in" in said and not hasattr(self, "scene"):
            return
        self.log.append(f"{name}.{said}")
        if "mirror_in" in said and self.moved and name in self.off:
            with pytest.raises(DiagnosticError, match="always.mirror_in"):
                call(self.of[name])
            self.log[-1] += "  # refused"
            return
        call(self.of[name])
        self.now = now
        if does is None:
            self.arranged(name)

    def play(self) -> None:
        """A chain of one or some edits, and how far one alone has come halfway."""
        name = str(self.rng.choice([k for k in self.of if k not in self.off]))
        edits = []
        for k in range(self.rng.integers(1, 4)):
            edits.append(self.pick(name, k == 0, True))
            if edits[0][2] is None:
                break
        now, half = copy.deepcopy(self.now), copy.deepcopy(self.now)
        for _, _, does in edits:
            if does is not None:
                does(now, 1., self.now)
                if not self.fine(now):
                    return
        said = ".".join(words for words, *_ in edits)
        self.log.append(f"play {name}.animate.{said}")

        chain = self.of[name].animate(run_time=.5, rate_func=linear)
        for _, call, _ in edits:
            chain = call(chain)
        self.scene.play(chain)
        if len(edits) == 1 and edits[0][2] is not None:
            edits[0][2](half, .5, self.now)
            self.keep(self.frame + 1, half)
        self.now = now
        self.frame += 2
        if edits[0][2] is None:
            self.arranged(name)

    # -- against the package -----------------------------------------------------------------------------------------------
    def check(self, film: Film) -> None:
        forms = [k for n in film.ev.nodes if n["kind"]["type"] == "FormLamp" and film.ev.frames[0][k := str(n["id"])]["visible"]]
        assert len(forms) == (self.lit is not None)
        for frame, now, (eye, *axes) in self.seen:
            lights = [x for x in film.lights(frame) if "default" not in x.node["key"]]
            assert sorted(x.node["key"] for x in lights) == [k for k in ("panel", "sun") if k not in self.off], frame
            assert sorted(x.node["key"] for x in lights if x.on) == [k for k in ("panel", "sun") if now[k].on], frame
            (panel, p), (sun, s) = ((next((x for x in lights if x.node["key"] == k), None), now[k]) for k in ("panel", "sun"))
            aim, (w, h) = self.aim(p, now), self.size(p)
            far = np.linalg.norm(p.at - aim)
            if p.on:
                power = p.much * p.made * (1 if p.unit == "power" else p.lumens)
                close(panel.at, p.at, 1e-5), close(panel.size, (w, h), 1e-5), close(panel.power, power, 1e-4 * power)
                if far > .1:
                    lux = power / (math.pi * w * h) * lighting.on_the_axis(w, h, far)
                    close(panel.way, (aim - p.at) / far, 1e-5), close(panel.across[2], 0), close(panel.lux(aim), lux, .05 * lux)
            if s.on:
                close(sun.illuminance, s.made * s.much)
                if s.way is not None:
                    close(sun.way, -unit(s.way), 1e-5)
            for x, o in ((panel, p), (sun, s)):
                if o.on:
                    close((x.specular, x.diffuse), [o.parts.get(part, 1.) for part in ("specular", "diffuse")])
            for n in forms:
                has = film.ev.frames[frame][n]["properties"]
                at, gain = [float.fromhex(v) for v in has["translation"]], float.fromhex(has["light_gain"][0])
                o = now[self.lit]
                close(gain, o.much * o.made / ONE / (o.lumens if o.unit == "power" else 1), 1e-5)
                if self.lit == "panel":
                    deep = (eye - aim) @ axes[2]
                    k = 4 / (.2 * deep)
                    close(at, k * (np.array([(p.at - eye) @ a for a in axes]) + (0, 0, deep)), 1e-4)
                elif s.way is not None:
                    close(at, [unit(s.way) @ a for a in axes], 1e-5)


class Alone:
    """A film of which one frame is built."""

    def __init__(self, scene, at: Fraction):
        self.to_wire = lambda: scene.to_wire(at=at)


def lit(film: Film, frame: int) -> dict:
    return {x.node["key"]: np.array([*x.at, *x.way, *(x.size if x.size is not None else ()), x.power, x.illuminance, x.specular, x.diffuse])
            for x in film.lights(frame) if x.on}


@pytest.mark.parametrize("seed", range(240))
def test_lamps_edited_in_any_order_are_as_worked_out(pld_ir, tmp_path, seed) -> None:  # noqa: F811
    story = Story.__new__(Story)
    try:
        story.__init__(seed)
        film = Film(pld_ir, story.scene, tmp_path)
        story.check(film)
        frame = int(story.rng.integers(story.frame))
        alone, whole = lit(Film(pld_ir, Alone(story.scene, Fraction(frame, FPS)), tmp_path), frame), lit(film, frame)
        assert alone.keys() == whole.keys(), frame
        for key, has in whole.items():
            close(alone[key], has, 1e-9)
    except Exception as e:
        raise AssertionError("\n".join(story.log)) from e
