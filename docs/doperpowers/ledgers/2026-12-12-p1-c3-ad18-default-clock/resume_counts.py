"""Every updater call around one play, in order, through the pinned release's real Scene (C3 V10, for the AD18
lifecycle page's port of Mobject.suspend_updating, resume_updating and update). Each call is printed with the dt
it received, the place in the play it falls (the release function that leads to it: begin, a frame's
update_to_time, finish, clean_up_from_scene, the play's after-loop update in play_internal), and the chain of the
release's own functions between that place and the updater, with their source lines, so each count can be traced
to the line producing it. 30 fps, plays of 0.1 s (3 frames). Run under the pinned venv:
    python -I -B resume_counts.py"""
import inspect
import os
import sys
import tempfile

import manim
from manim import (RIGHT, UP, AnimationGroup, Dot, Scene, Square, Succession, Triangle, tempconfig)

MANIM = os.path.dirname(manim.__file__)
PLACES = ("begin", "update_to_time", "finish", "clean_up_from_scene", "play_internal", "compile_animation_data")
LOG = []


ORIG = {}  # id of each original mobject -> its name


def where(m):
    """(object, place, chain): which object the call is on (the original, or a copy an animation holds, by the
    attribute that holds it), the outermost release place below Scene.play, and the release frames from it down."""
    chain, place, on = [], "other", ORIG.get(id(m))
    f = sys._getframe(2)
    while f is not None:
        fn = f.f_code.co_filename
        if fn.startswith(MANIM):
            chain.append(f"{f.f_code.co_name}@{os.path.relpath(fn, MANIM)}:{f.f_lineno}")
            if on is None and f.f_code.co_name == "update_mobjects" and "mob" in f.f_locals:
                anim, mob = f.f_locals["self"], f.f_locals["mob"]
                role = next((r for r in ("starting_mobject", "target_mobject", "target_copy", "mobject")
                             if getattr(anim, r, None) is mob), "?")
                on = f"a copy: {type(anim).__name__}.{role}" + ("" if mob is m else " (a member of it)")
            if f.f_code.co_name in PLACES:
                place = f.f_code.co_name
                break
        f = f.f_back
    return on or "another object", place, " < ".join(chain)


def dt_up(name):
    def u(m, dt):
        on, place, chain = where(m)
        LOG.append((name, round(dt, 6), place, chain, on))
    return u


def plain_up(name):
    def u(m):
        on, place, chain = where(m)
        LOG.append((name, None, place, chain, on))
    return u


def levels(n):
    """A chain of n mobjects, each the parent of the next, each with its own dt updater (P, C, G)."""
    names = "PCG"[:n]
    mobs = [Square(2.0), Square(1.0), Dot()][:n]
    for parent, child in zip(mobs, mobs[1:]):
        parent.add(child)
    for name, m in zip(names, mobs):
        m.add_updater(dt_up(name))
        ORIG[id(m)] = f"{name} itself"
    return mobs


def case_single2(sc):
    p, c = levels(2)
    sc.add(p)
    return [p.animate.shift(RIGHT)]


def case_single3(sc):
    p, c, g = levels(3)
    sc.add(p)
    return [p.animate.shift(RIGHT)]


def case_group(sc):
    p, c = levels(2)
    sc.add(p)
    return [AnimationGroup(p.animate.shift(RIGHT), c.animate.shift(UP))]


def case_succession(sc):
    p, c = levels(2)
    sc.add(p)
    return [Succession(p.animate(run_time=0.1).shift(RIGHT), p.animate(run_time=0.1).shift(UP))]


def case_no_suspend(sc):
    p, c = levels(2)
    sc.add(p)
    return [p.animate(suspend_mobject_updating=False).shift(RIGHT)]


def case_plain_beside_dt(sc):
    p = Square()
    ORIG[id(p)] = "P itself"
    p.add_updater(plain_up("P plain"))
    p.add_updater(dt_up("P dt"))
    sc.add(p)
    return [p.animate.shift(RIGHT)]


CASES = {
    "a single .animate on P; P and its child C each have a dt updater (two levels)": case_single2,
    "the same with three levels (P > C > G)": case_single3,
    "AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C": case_group,
    "Succession(P.animate.shift(RIGHT), P.animate.shift(UP)), each 0.1 s": case_succession,
    "a single .animate on P with suspend_mobject_updating=False (two levels)": case_no_suspend,
    "a non-dt updater listed before a dt updater on one mobject P (no child)": case_plain_beside_dt,
}

print(f"manim.__version__ = {manim.__version__}")
for title, build in CASES.items():
    LOG.clear()
    ORIG.clear()

    class S(Scene):
        def construct(self):
            anims = build(self)
            LOG.append(("--- self.play starts", None, "", "", ""))
            self.play(*anims, **({} if isinstance(anims[0], Succession) else {"run_time": 0.1}))
            tops = ", ".join(next((v for k, v in ORIG.items() if k == id(m)), type(m).__name__ + " (not an original)")
                             + (" holding " + ", ".join(ORIG.get(id(x), type(x).__name__) for x in m.submobjects)
                                if m.submobjects else "") for m in self.mobjects)
            LOG.append((f"--- self.play returned; scene.mobjects is now [{tops}]; a 0.1 s play of an unrelated "
                        "triangle follows", None, "", "", ""))
            self.play(Triangle().animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
                                                             "dry_run": True, "disable_caching": True, "media_dir": media,
                                                             "verbosity": "ERROR", "progress_bar": "none"}):
        S().render()
    print(f"\n### {title}\n")
    counts, seg = {}, "before the play"
    for name, dt, place, chain, on in LOG:
        if name.startswith("---"):
            print(name)
            seg = "the play" if "starts" in name else "the triangle's play after it"
            continue
        print(f"  {name:8s} dt={dt!s:9s} {place:22s} on {on:44s} {chain}")
        counts[(seg, name, place, on)] = counts.get((seg, name, place, on), 0) + 1
    print("  counts:")
    for (sg, n, p, o), k in counts.items():
        print(f"    in {sg}: {n} at {p}, on {o}: {k}")
