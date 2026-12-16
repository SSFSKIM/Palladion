"""Pinned Manim CE 0.20.1, 10 fps: the suspension flag (`updating_suspended`) of each tracked object at
the scene's update pass of every drawn frame, and every top-level `suspend_updating` / `resume_updating`
an animation makes (which animation, on which drawn frame, which tracked flags it changed), in the
shapes `release_spans` is held to (C3 V3, the release-spans head).

The flag is read when the frame is rendered: `Scene.update_to_time` runs the scene's `update_mobjects`
after every animation's `update_mobjects` and `interpolate`, and nothing changes a flag between it and
the render. An event's frame is the index of the next frame drawn after it: a play's begin pass belongs
to its first frame, a hand-off inside `interpolate` to the frame being drawn, the finish pass to the
frame after the play's last. A span is a maximal run of frames whose flag is set, `[start, end)`, with
the tag of the last animation whose suspend set the flag on the start frame and of the last whose resume
cleared it on the end frame (the read's `opener` and `closer`).

`H(m, t)` is `AnimationGroup(Wait(t), group=m)`; STRUCTURAL is a group that suspends and groups nothing,
the release's form of the SDK's `Parallel` inside a play. Waits after a play are rendered
(frozen_frame=False). Output: one JSON object, shape name -> {frames, flags, spans, events}.

Run: env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 \
  <pinned Manim CE 0.20.1 venv>/bin/python -P -s release_spans_runs.py > release_spans_runs.json
Shape names after the script's name run those alone (their objects merged into the record by hand)."""
import json
import sys

from manim import *
from manim.animation.animation import Animation
from manim.mobject.mobject import _AnimationBuilder

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10
STRUCTURAL = dict(group=Group(), suspend_mobject_updating=False)

LOG, TRACK, ROWS = None, {}, []


def _wrap(orig, op):
    def f(self, recursive=True):
        caller = sys._getframe(1).f_locals.get("self")
        top = LOG is not None and isinstance(caller, Animation)
        before = {n: m.updating_suspended for n, m in TRACK.items()} if top else None
        out = orig(self, recursive)
        if top:
            changed = sorted(n for n, m in TRACK.items() if m.updating_suspended != before[n])
            LOG.append([len(ROWS), op, getattr(caller, "tag", type(caller).__name__), changed])
        return out
    return f


Mobject.suspend_updating = _wrap(Mobject.suspend_updating, "suspend")
_build = _AnimationBuilder.build


def _tagged_build(self):  # a `.animate`'s tag carried to the animation the play builds from it
    a = _build(self)
    if hasattr(self, "tag"):
        a.tag = self.tag
    return a


_AnimationBuilder.build = _tagged_build
Mobject.resume_updating = _wrap(Mobject.resume_updating, "resume")


def tag(a, name):
    a.tag = name
    return a


def H(m, t, name="h", **kw):
    return tag(AnimationGroup(Wait(t), group=m, **kw), name)


def spans(flags, log, name):
    def last(f, op):
        got = [e[2] for e in log if e[0] == f and e[1] == op and name in e[3]]
        return got[-1] if got else None
    out, cur, start = [], False, None
    for f, v in enumerate(flags + [False]):
        if v and not cur:
            cur, start = True, f
        elif not v and cur:
            out.append([start, f, last(start, "suspend"), last(f, "resume")])
            cur = False
    return out


class S(Scene):
    def run(self, title, objs, body):
        global LOG, TRACK, ROWS
        if sys.argv[1:] and title not in sys.argv[1:]:
            return
        LOG, TRACK, ROWS = [], dict(objs), []
        flags = {n: [] for n in objs}
        calls = {n: {"pass": [], "zero": [], "copies": []} for n in objs}
        now = {n: set() for n in objs}
        real = self.renderer.render

        def updater(n, obj):
            def up(m, dt):  # where the release calls it: a frame's update pass (Scene.update_mobjects from update_to_time), a copy, or elsewhere
                # (a resume's zero step, the after-loop update, a wait's entry: not recorded)
                if m is not obj:
                    now[n].add("copies")
                    return
                f = sys._getframe(1)
                while f is not None:
                    if f.f_code.co_name == "update_mobjects" and f.f_code.co_filename.endswith("scene.py") and \
                            f.f_back is not None and f.f_back.f_code.co_name == "update_to_time":
                        now[n].add("pass" if dt else "zero")
                        return
                    f = f.f_back
            return up

        ups = {n: updater(n, m) for n, m in objs.items()}
        for n, m in objs.items():
            m.add_updater(ups[n])

        def render(scene, time, moving):
            k = len(ROWS)
            ROWS.append(None)
            for n, m in TRACK.items():
                flags[n].append(bool(m.updating_suspended))
                for kind in now[n]:
                    calls[n][kind].append(k)
                now[n].clear()
            real(scene, time, moving)

        self.renderer.render = render
        try:
            body(*objs.values())
        except Exception as e:  # noqa: BLE001 - the release refuses the shape: record that
            RESULT[title] = {"refused": f"{type(e).__name__}: {e}"}
        else:
            RESULT[title] = {"frames": len(ROWS),
                             "flags": {n: "".join("s" if v else "." for v in fl) for n, fl in flags.items()},
                             "spans": {n: spans(flags[n], LOG, n) for n in objs},
                             "calls": calls,
                             "events": LOG}
        self.renderer.render = real
        LOG = None
        for n, m in objs.items():
            m.remove_updater(ups[n])
        self.remove(*self.mobjects)

    def construct(self):
        P = self.play
        W = lambda t=1.0: self.wait(t, frozen_frame=False)  # noqa: E731

        def dot(*xy):
            return Dot(np.array([*xy, 0.0])) if xy else Dot()

        def fam():
            c1, c2 = Square(), Circle()
            return {"P": VGroup(c1, c2), "c1": c1, "c2": c2}

        def x1():
            return {"x": dot()}

        def xy():
            return {"x": dot(), "y": dot(-2, -1)}

        def pc1():
            c1 = Square()
            return {"P": VGroup(c1), "c1": c1}

        def adding(body):  # every tracked object on the scene first, as the SDK's s.add(...)
            def run(*ms):
                self.add(*ms)
                body(*ms)
            return run

        R = self.run
        # -- the suspension runs (R1-R6), in forms the SDK writes ----------------------------------
        R("r1a", fam(), adding(lambda p, c1, c2: (P(H(p, 1)), W(.3))))
        R("r1b", fam(), adding(lambda p, c1, c2: (P(H(c1, 1)), W(.3))))
        R("r2s", x1(), adding(lambda x: (P(Succession(H(x, .5, "a"), Wait(.3), H(x, .5, "b"))), W(.3))))
        R("r2l", x1(), adding(lambda x: (P(tag(AnimationGroup(H(x, .5, "a"), Wait(.3), H(x, .5, "b"), lag_ratio=1),
                                               "g")), W(.3))))
        R("r3", x1(), adding(lambda x: (P(H(x, 2, "long"), Succession(Wait(.5), H(x, 1))), W(.3))))
        R("r3b", x1(), adding(lambda x: (P(Succession(Wait(.5), H(x, 1)), Wait(2)), W(.3))))
        R("r4", x1(), adding(lambda x: (P(H(x, 2, "long"), tag(AnimationGroup(Wait(.5), H(x, 1), lag_ratio=1), "g")),
                                        W(.3))))
        R("r4b", x1(), adding(lambda x: (P(tag(AnimationGroup(Wait(.5), H(x, 1), lag_ratio=1), "g"), Wait(2)), W(.3))))
        R("r5", x1(), adding(lambda x: (P(H(x, 2, "a"), H(x, 1, "b")), W(.3))))
        R("r5b", pc1(), adding(lambda p, c1: (P(H(p, 2, "a"), H(c1, 1, "b")), W(.3))))
        R("r6a", pc1(), adding(lambda p, c1: (P(H(p, 2, "a"), Succession(H(c1, 1, "b"))), W(.3))))
        R("r6b", pc1(), adding(lambda p, c1: (P(H(c1, 2, "a"), Succession(H(p, 1, "b"))), W(.3))))
        R("r7", x1(), adding(lambda x: (P(Succession(AnimationGroup(H(x, .5), Wait(1), **STRUCTURAL), Wait(.5),
                                                     **STRUCTURAL)), W(.3))))
        R("r8a", x1(), adding(lambda x: (P(Succession(H(x, 1, "a"), Wait(1)), Succession(Wait(1), H(x, 1, "b"))),
                                         W(.3))))
        R("r8b", x1(), adding(lambda x: (P(Succession(Wait(1), H(x, 1, "b")), Succession(H(x, 1, "a"), Wait(1))),
                                         W(.3))))
        R("r9a", x1(), adding(lambda x: (P(Succession(Wait(1), H(x, 1, "a")), Succession(Wait(3), H(x, 1, "b"))),
                                         W(.5))))
        R("r9b", x1(), adding(lambda x: (P(Succession(Wait(1), H(x, 2, "a")), Succession(Wait(2), H(x, 1, "b"))),
                                         W(.5))))
        # -- the architectural read's runs ----------------------------------------------------------
        R("live-first", x1(), adding(lambda x: (P(tag(Indicate(x, run_time=1), "ind"), H(x, 2)), W())))
        R("live-second", x1(), adding(lambda x: (P(H(x, 2), tag(Indicate(x, run_time=1), "ind")), W())))
        R("fadein-group", x1(), lambda x: (P(tag(AnimationGroup(tag(FadeIn(x), "fade"), Wait(2)), "g")), W()))
        R("lagged-animate", xy(), adding(lambda x, y: (
            P(tag(LaggedStart(tag(x.animate.shift(RIGHT), "ax"), tag(y.animate.shift(UP), "ay"), lag_ratio=.5),
                  "g")), W())))
        R("nested-implicit", xy(), adding(lambda x, y: (
            P(tag(AnimationGroup(tag(AnimationGroup(tag(Indicate(x), "ix"), Wait(.5)), "inner"),
                                 tag(Indicate(y, run_time=2), "iy")), "outer")), W())))
        R("nested-explicit", xy(), adding(lambda x, y: (
            P(tag(AnimationGroup(H(x, 1, "inner"), tag(Indicate(y, run_time=2), "iy")), "outer")), W())))
        R("nested-outer-group", xy(), adding(lambda x, y: (
            P(tag(AnimationGroup(tag(AnimationGroup(tag(Indicate(x), "ix")), "inner"), Wait(2), group=y), "outer")),
            W())))
        R("succession-lagged", x1(), adding(lambda x: (P(Succession(H(x, 1, "a"), H(x, 1, "b"), lag_ratio=.5)), W())))
        R("succession-early-begin", x1(), adding(lambda x: (
            P(tag(LaggedStart(Wait(1), Succession(H(x, 1, "a"), Wait(.5)), lag_ratio=1), "g")), W())))
        R("succession-wait-.9", x1(), adding(lambda x: (P(Succession(H(x, 1), Wait(.9))), W())))
        R("succession-rt-1.9", x1(), adding(lambda x: (P(Succession(H(x, 1), Wait(1), run_time=1.9)), W())))
        R("squish-early-finish", x1(), adding(lambda x: (
            P(Succession(H(x, 1, "a"), H(x, 1, "b"), rate_func=squish_rate_func(linear, 0, .5))), W())))
        R("zero-member-beside", xy(), adding(lambda x, y: (P(H(y, 0, "z"), H(x, 1)), W())))
        R("zero-member-succession", xy(), adding(lambda x, y: (P(Succession(H(y, 0, "z"), Wait(1)), H(x, 1)), W())))
        R("subframe-alone", x1(), adding(lambda x: (P(H(x, .05)), W())))
        R("subframe-beside-wait", x1(), adding(lambda x: (P(H(x, .05), Wait(1)), W())))
        R("nested-succession-group", {"d": Square()}, adding(lambda d: (  # V3's unsequenced case, 2026-12-13
            W(.5), P(tag(AnimationGroup(tag(Succession(Wait(1), group=d), "succ")), "outer")), W(.5))))
        # -- V5's head-1 shapes (holder_ends.py), the flag of x -------------------------------------
        mv = lambda y: tag(y.animate(run_time=2).shift(RIGHT), "move")  # noqa: E731
        R("v5-brief", xy(), adding(lambda x, y: (P(H(x, .01), mv(y)), W())))
        R("v5-brief-ii", xy(), adding(lambda x, y: (P(H(x, .01)), P(mv(y)), W())))
        R("v5-brief-1f", xy(), adding(lambda x, y: (P(H(x, .01, run_time=.1)), P(mv(y)), W())))
        R("v5-handoff", xy(), adding(lambda x, y: (
            P(Succession(tag(AnimationGroup(tag(Indicate(x, run_time=1), "ind")), "g"), Wait(1)), mv(y)), W())))
        R("v5-live", xy(), adding(lambda x, y: (P(tag(Indicate(x, run_time=1), "ind"), mv(y)), W())))
        R("v5-overlap-brief", x1(), adding(lambda x: (P(H(x, .01, "brief"), H(x, 2, "long")), W())))
        R("v5-beside-succession", x1(), adding(lambda x: (
            P(H(x, 2, "long"), Succession(tag(Indicate(x, run_time=1), "ind"), Wait(1))), W())))
        R("v5-pinned-dropped", x1(), adding(lambda x: (  # the read's form of a pin: a Wait-led Succession branch
            P(H(x, 2, "long"), Succession(Wait(.5), tag(Indicate(x, run_time=1), "ind"))), W())))
        R("v5-pinned-dropped-lagged", x1(), adding(lambda x: (  # V5's own form: a lagged group
            P(H(x, 2, "long"), tag(AnimationGroup(Wait(.5), tag(Indicate(x, run_time=1), "ind"), lag_ratio=1), "g")),
            W())))
        # -- read a17c742f's scenes (2026-12-13), each as the reader built it ----------------------------------------
        R("read-2a-fadeout-unsuspended", x1(), adding(lambda x: (
            P(tag(FadeOut(x, suspend_mobject_updating=False), "out"), Wait(2)), W())))
        R("read-2b-fadeout-in-branch", x1(), adding(lambda x: (P(Succession(tag(FadeOut(x), "out"), Wait(1)), Wait(3)),
                                                               W())))
        R("read-3-rotate-beside", xy(), adding(lambda x, y: (W(1), P(tag(Rotate(y, 1), "rot")), W(1))))
        R("read-4-replacement", xy(), lambda x, y: (self.add(x), P(ReplacementTransform(x, y)), W()))
        R("read-4-matching-shapes", xy(), lambda x, y: (self.add(x), P(TransformMatchingShapes(x, y)), W()))
        R("read-4-fade-transform", xy(), lambda x, y: (self.add(x), P(FadeTransform(x, y)), W()))
        R("read-5-changespeed-fadein", x1(), lambda x: (
            P(tag(AnimationGroup(ChangeSpeed(FadeIn(x), {0: 1, 1: 1}), Wait(2)), "g")), W()))
        R("read-5-changespeed-fadein-unsuspended", x1(), lambda x: (
            P(tag(AnimationGroup(ChangeSpeed(FadeIn(x, suspend_mobject_updating=False), {0: 1, 1: 1}), Wait(2)),
                  "g")), W()))
        R("read-6-zero-duration-group", x1(), lambda x: (
            P(AnimationGroup(FadeIn(x), Wait(1), run_time=0, rate_func=lambda t: t), Wait(1)), W()))
        # -- C3's counter-scene to the .animate fence (2026-12-13): the target copied while x is suspended by hand
        def hand_suspended(x):
            self.add(x)
            x.suspend_updating()
            P(Succession(tag(Rotate(x), "rot"), tag(x.animate.shift(RIGHT), "ax")))
            W()
        R("animate-target-hand-suspended", x1(), hand_suspended)
        R("animate-after-holder", x1(), adding(lambda x: (P(Succession(H(x, 1), tag(x.animate.shift(RIGHT), "ax"))),
                                                          W())))
        # -- read afeee00fb1e391826's scenes (C3's consequence rule, 2026-12-13): each outside the forms --------------
        def vg():
            a, b = dot(), dot(-1, 0)
            return {"g": VGroup(a, b), "a": a, "b": b}
        R("read-c5-rotate-vgroup", vg(), lambda g, a, b: (self.add(g), P(tag(Rotate(g), "rot")), W()))
        R("read-c5-indicate-vgroup", vg(), lambda g, a, b: (self.add(g), P(tag(Indicate(g), "ind")), W()))
        R("read-c6-nested-parallel", xy(), adding(lambda x, y: (
            P(tag(FadeOut(x), "out")), P(AnimationGroup(tag(Indicate(x), "ind"), Wait(1), **STRUCTURAL), Wait(1)),
            W())))
        R("read-c7-pinned-root", xy(), lambda x, y: (self.add(y), W(1), P(tag(FadeIn(x), "fade"))))
        R("read-c8-pinned-first", xy(), adding(lambda x, y: (W(1), P(tag(Indicate(y), "ind")), W())))
        R("read-c8-pinned-after-wait", xy(), adding(lambda x, y: (W(1), W(1), P(tag(Indicate(y), "ind")), W())))
        # -- the one-frame hole on trunk --------------------------------------------------------------
        R("trunk-hole", x1(), adding(lambda x: (P(H(x, .01)), W(1))))


RESULT = {}
S().render()
json.dump(RESULT, sys.stdout, indent=1, sort_keys=False)
print()
