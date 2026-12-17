"""The release's play lifecycle between its updater calls, recorded (C3 boundary execution, the page's
sections 1 and 3.5: the stream the builder executes, and the ledger's bindings, are checked against it).
Imported by a generator that plays its cases through the release's loop (`updater_calls.run`'s form),
under the pinned venv, never in a test.

`install(where)` wraps the release's lifecycle methods once; `where()` gives `(frame, item, calls)`: the
frames written so far, the item running (the generator's numbering) and how many updater calls the case
has recorded, which places each event among those calls. `reset()` starts a case; `columns()` gives its
events as golden columns (`FIELDS`). Nothing is wrapped but the methods below, each calling the
release's own first or last and changing no argument or result: `Scene.play`, `Scene.wait` and `Wait`
are not wrapped.

An event is one of (`KINDS`):

- `add_pass`: `Scene.add_mobjects_from_animations` (a play's or a wait's add pass);
- `setup`: an outermost `Animation._setup_scene` (none inside another's: a group's set-up of its members
  is its own), so a play's top-level set-ups and a `Succession`'s set-up of the member it activates;
- `suspend`, `resume`: an outermost `Mobject.suspend_updating` / `resume_updating` (their recursion
  over members is the call's own); `path` is the animation whose `begin`, `interpolate` or `finish`
  made it, None in the body;
- `begin`: a leaf's `begin` (not a group's, which is its members' and its suspend), recorded when it
  returns: after its copies, its suspend and its `interpolate(0)`;
- `interpolate`: a leaf's `interpolate(alpha)`, other than the `interpolate(0)` and `interpolate(1)`
  its own `begin` and `finish` make; `alpha` is the number the release passed, `alpha_type` its type;
- `finish`: a leaf's `finish`, recorded on entry (its `interpolate(1)`, before its resume);
- `cleanup`: an outermost `clean_up_from_scene`;
- `pass`: `Scene.update_mobjects(dt)` (a frame's pass, a non-static wait's entry, the after-loop pass);
- `draw`: the renderer's `add_frame` (`count` frames).

A leaf is an animation that is not an `AnimationGroup`; a `ChangeSpeed` is passed through (its
animation takes its path, its own methods record nothing). `path` is the animation's place in its play:
its index among the play's animations, then its index among each enclosing group's `animations`. The
lone `Wait` of a wait (a play of one `Wait`, the release's `Scene.wait`) records nothing of its own (the
SDK's root `Wait` has no lifecycle); a `Wait` among other animations is a leaf like any other.
"""

from __future__ import annotations

import functools
import math

from manim import Scene
from manim.animation.animation import Animation, Wait
from manim.animation.composition import AnimationGroup
from manim.animation.speedmodifier import ChangeSpeed
from manim.mobject.mobject import Mobject
from manim.renderer.cairo_renderer import CairoRenderer

from _golden import f64

KINDS = ("add_pass", "setup", "suspend", "resume", "begin", "interpolate", "finish", "cleanup", "pass", "draw")
FIELDS = ["kind", "frame", "item", "path", "class", "alpha", "alpha_type", "dt", "count", "calls"]
METHODS = ("begin", "finish", "interpolate", "clean_up_from_scene", "_setup_scene")

S: dict = {"events": [], "stack": [], "paths": {}, "skip": set(), "where": None}


def reset() -> None:
    S.update(events=[], stack=[], paths={}, skip=set())


def _record(kind, anim=None, path=None, alpha=None, dt=None, count=None) -> None:
    frame, item, calls = S["where"]()
    if anim is not None:
        path = S["paths"].get(id(anim), (None, None))[1]
    S["events"].append([kind, float(frame), float(item), None if path is None else list(path),
                        None if anim is None else type(anim).__name__,
                        math.nan if alpha is None else float(alpha), None if alpha is None else type(alpha).__name__,
                        math.nan if dt is None else float(dt), math.nan if count is None else float(count),
                        float(calls)])


def _place(anims) -> None:
    """Each animation of a play by its path (the module's docstring); a wait's lone `Wait` skipped."""
    def walk(a, path):
        S["paths"][id(a)] = (a, path)  # the animation kept, so its id is not reused
        if isinstance(a, ChangeSpeed):
            walk(a.anim, path)
        elif isinstance(a, AnimationGroup):
            for i, m in enumerate(a.animations):
                walk(m, path + (i,))

    anims = list(anims)
    for k, a in enumerate(anims):
        walk(a, (k,))
    if len(anims) == 1 and isinstance(anims[0], Wait):
        S["skip"].add(id(anims[0]))


def _leaf(a) -> bool:
    return not isinstance(a, (AnimationGroup, ChangeSpeed)) and id(a) not in S["skip"]


def _innermost_animation():
    for who, method in reversed(S["stack"]):
        if isinstance(who, Animation) and method in ("begin", "interpolate", "finish"):
            return who
    return None


def _animation_method(method, real):
    @functools.wraps(real)
    def wrapped(self, *args, **kwargs):
        st = S["stack"]
        nested = any(w is self and m == method for w, m in st)  # a class's `super()` chain: one event
        outer = not any(m == method for _, m in st)
        if not nested:
            if method == "interpolate" and _leaf(self) and \
                    not any(w is self and m in ("begin", "finish") for w, m in st):
                alpha = args[0] if args else kwargs["alpha"]
                _record("interpolate", self, alpha=alpha)
            elif method == "finish" and _leaf(self):
                _record("finish", self)
            elif method == "_setup_scene" and outer and id(self) not in S["skip"]:
                _record("setup", self)
            elif method == "clean_up_from_scene" and outer and id(self) not in S["skip"]:
                _record("cleanup", self)
        st.append((self, method))
        try:
            out = real(self, *args, **kwargs)
        finally:
            st.pop()
        if not nested and method == "begin" and _leaf(self):
            _record("begin", self)
        return out
    return wrapped


def _mobject_method(kind, real):
    @functools.wraps(real)
    def wrapped(self, *args, **kwargs):
        st = S["stack"]
        if not any(m == kind for _, m in st):
            anim = _innermost_animation()
            if anim is None:
                _record(kind)
            else:
                _record(kind, anim)
        st.append((self, kind))
        try:
            return real(self, *args, **kwargs)
        finally:
            st.pop()
    return wrapped


def _classes(root) -> list:
    out, todo = [], [root]
    while todo:
        c = todo.pop()
        out.append(c)
        todo.extend(c.__subclasses__())
    return out


def install(where) -> None:
    """Wraps the lifecycle methods (the module's docstring), once; `where()` gives `(frame, item, calls)`."""
    if S["where"] is not None:
        raise RuntimeError("the lifecycle is installed once")
    S["where"] = where
    for c in _classes(Animation):
        for method in METHODS:
            if method in c.__dict__:
                setattr(c, method, _animation_method(method, c.__dict__[method]))
    for c in _classes(Mobject):
        for method, kind in (("suspend_updating", "suspend"), ("resume_updating", "resume")):
            if method in c.__dict__:
                setattr(c, method, _mobject_method(kind, c.__dict__[method]))

    add_pass, update, add_frame = (Scene.add_mobjects_from_animations, Scene.update_mobjects,
                                   CairoRenderer.add_frame)

    def add_mobjects_from_animations(self, animations):
        _place(animations)
        _record("add_pass")
        return add_pass(self, animations)

    def update_mobjects(self, dt):
        _record("pass", dt=dt)
        return update(self, dt)

    def frame(self, f, num_frames=1):
        if not self.skip_animations:
            _record("draw", count=num_frames)
        return add_frame(self, f, num_frames)

    Scene.add_mobjects_from_animations = add_mobjects_from_animations
    Scene.update_mobjects = update_mobjects
    CairoRenderer.add_frame = frame


def columns() -> dict:
    """The case's events as golden columns (`FIELDS`): numbers as `f64`, the rest as lists."""
    ev = S["events"]
    col = lambda i: [e[i] for e in ev]  # noqa: E731
    return {"kind": col(0), "frame": f64(col(1)), "item": f64(col(2)), "path": col(3), "class": col(4),
            "alpha": f64(col(5)), "alpha_type": col(6), "dt": f64(col(7)), "count": f64(col(8)),
            "calls": f64(col(9))}


def check(kinds=KINDS) -> None:
    """Every event is of a known kind and every wrapped call returned (the stack is empty)."""
    assert not S["stack"], S["stack"]
    assert all(e[0] in kinds for e in S["events"])
