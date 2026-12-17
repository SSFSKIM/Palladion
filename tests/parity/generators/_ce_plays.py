"""What a Manim CE scene plays and calls, as the release runs it: the records the served-read admission
(python/palladion/animation/bake.py, `_records`) is derived from. Each record is read off the CE objects the run
uses at the moment it uses them:

- a play's animations at `Scene.begin_animations`, after `Scene.compile_animations` has set the play's own
  keywords on them (its run time, its rate): the class, the subject and its members' classes in order, the rate
  function by name, the base keywords, the introducer and remover flags (`is_introducer()`, `is_remover()`), a
  fade's shift vector, point target and scale, an Indicate's scale and colour, an `.animate`'s methods with their
  arguments, and a container's members, each described in turn (`CONTAINERS`);
- the construct's own `Scene.add` and `ValueTracker.set_value` calls, outside any play (an add a play makes, a
  tracker's own construction and a set on an `.animate` builder's target copy are no such call).

Runs under the pinned release's venv only, from the generators that import it."""

import functools
import numbers
import os
import sys

import manim
import numpy as np
from manim import ManimColor, Mobject, ValueTracker


def shape(m) -> list:
    """`[class name, [each member's shape, in order]]`."""
    return [type(m).__name__, [shape(s) for s in m.submobjects]]


def value(v):
    """`v` as JSON: numbers as floats, vectors and sequences as lists, anything else by its type's name."""
    if v is None or isinstance(v, str):
        return v
    if isinstance(v, (bool, np.bool_)):
        return bool(v)
    if isinstance(v, numbers.Real):
        return float(v)
    if isinstance(v, np.ndarray):
        return [value(x) for x in v.tolist()]
    if isinstance(v, (list, tuple)):
        return [value(x) for x in v]
    if isinstance(v, dict):
        return {str(k): value(x) for k, x in sorted(v.items())}
    return {"opaque": type(v).__name__}


def describe(anim) -> dict:
    """One animation of a play, as run."""
    d = {"play": type(anim).__name__, "subjects": [shape(anim.mobject)], "run_time": value(anim.run_time),
         "rate_func": anim.rate_func.__name__, "lag_ratio": value(anim.lag_ratio),
         "reverse_rate_function": bool(anim.reverse_rate_function),
         "suspend_mobject_updating": bool(anim.suspend_mobject_updating),
         "introducer": bool(anim.is_introducer()), "remover": bool(anim.is_remover())}
    if hasattr(anim, "shift_vector"):  # a fade's own
        d.update(shift=value(anim.shift_vector), point_target=bool(anim.point_target), scale=value(anim.scale_factor))
    if hasattr(anim, "methods"):  # an `.animate`'s
        d["methods"] = [[m.method.__name__, value(list(m.args)), value(dict(m.kwargs))] for m in anim.methods]
    if type(anim).__name__ == "Indicate":  # its own: the scale and the colour, by its hex code
        d.update(scale_factor=value(anim.scale_factor), color=ManimColor(anim.color).to_hex())
    if type(anim).__name__ in CONTAINERS:  # a container's own: each member, as run
        d["members"] = [describe(a) for a in anim.animations]
    return d


# the containers whose members a record holds (TransformMatchingShapes, an AnimationGroup too, groups its shapes in an
# order that varies between runs, and no admission reads its members)
CONTAINERS = ("AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession")


class recording:
    """`with recording(scene) as plays: scene.render()`: each play's animations and each of the construct's own
    calls, in the order run, appended to `plays`. `calls`: `(class, method name)` of further methods whose calls the
    scene's own code makes outside any play are recorded too, as `"<class>.<method>"` with the arguments (a call Manim
    makes inside one of its own methods is no such call)."""

    def __init__(self, scene, calls=()):
        self.scene, self.plays, self.calls = scene, [], tuple(calls)

    def __enter__(self) -> list:
        scene, out = self.scene, self.plays
        inside, copies, building = [0], set(), [0]
        play, begin, add = scene.play, scene.begin_animations, scene.add

        def played(*a, **k):
            inside[0] += 1
            try:
                return play(*a, **k)
            finally:
                inside[0] -= 1

        def begun():
            out.extend(describe(x) for x in scene.animations)
            return begin()

        def added(*mobjects):
            if not inside[0]:
                out.append({"call": "Scene.add", "subjects": [shape(m) for m in mobjects]})
            return add(*mobjects)

        self._init, self._set, self._target = ValueTracker.__init__, ValueTracker.set_value, Mobject.generate_target
        init, set_value, target = self._init, self._set, self._target

        @functools.wraps(init)  # the patched methods keep their names: an `.animate` records its methods by name
        def constructed(tracker, *a, **k):
            building[0] += 1
            try:
                return init(tracker, *a, **k)
            finally:
                building[0] -= 1

        @functools.wraps(set_value)
        def set_at_once(tracker, v):
            if not inside[0] and not building[0] and id(tracker) not in copies:
                out.append({"call": "ValueTracker.set_value", "subjects": [shape(tracker)], "args": [value(v)],
                            "kwargs": {}})
            return set_value(tracker, v)

        @functools.wraps(target)
        def targeted(mob, *a, **k):
            t = target(mob, *a, **k)
            copies.update(id(x) for x in t.get_family())
            return t

        manim_dir = os.path.dirname(manim.__file__)

        def recorded(cls, name):
            real = cls.__dict__[name]

            @functools.wraps(real)
            def call(mob, *a, **k):
                if not inside[0] and id(mob) not in copies and \
                        not sys._getframe(1).f_code.co_filename.startswith(manim_dir):
                    out.append({"call": f"{cls.__name__}.{name}", "subjects": [shape(mob)], "args": value(list(a)),
                                "kwargs": value(dict(k))})
                return real(mob, *a, **k)

            return call

        self._calls = [(cls, name, cls.__dict__[name]) for cls, name in self.calls]
        for cls, name, _ in self._calls:
            setattr(cls, name, recorded(cls, name))
        scene.play, scene.begin_animations, scene.add = played, begun, added
        ValueTracker.__init__, ValueTracker.set_value, Mobject.generate_target = constructed, set_at_once, targeted
        return out

    def __exit__(self, *exc) -> None:
        for cls, name, real in self._calls:
            setattr(cls, name, real)
        ValueTracker.__init__, ValueTracker.set_value, Mobject.generate_target = self._init, self._set, self._target
        for k in ("play", "begin_animations", "add"):
            self.scene.__dict__.pop(k, None)
