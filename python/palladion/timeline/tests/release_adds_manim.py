"""The pinned Manim's frames of `test_release_adds`' shapes: what a play puts on the scene
at its begin (`Scene.add_mobjects_from_animations`, an introducer's `_setup_scene`) and
where it paints. At every frame of every play, its index, the time into it, and the drawn
named leaves in paint order (the scene's lists flattened, members with points, each at its
first entry, as Manim's camera draws), each with its stroke opacity; and after the last
play, the same. Each play runs its own run time, which the tests' scenes give theirs too.
Run by the pinned Manim's interpreter at 10 fps, outside the tests (which never import
Manim); `release_adds_manim.json` holds what it wrote.
Usage: <pinned python> release_adds_manim.py release_adds_manim.json"""
import json
import sys

import manim as M
from manim.utils.iterables import remove_list_redundancies

M.config.dry_run = True
M.config.disable_caching = True
M.config.verbosity = "ERROR"
M.config.frame_rate = 10
out = {}


def run(name, body):
    frames = []

    class S(M.Scene):
        def drawn(self):
            fam = remove_list_redundancies([f for m in [*self.mobjects, *self.foreground_mobjects]
                                            for f in m.get_family()])
            return [[self.names[id(f)], round(float(f.get_stroke_opacity()), 3)] for f in fam
                    if f.has_points() and id(f) in self.names]

        def update_to_time(self, t):
            super().update_to_time(t)
            frames.append([self.k, round(float(t), 4), self.drawn()])

        def construct(self):
            self.k = -1
            self.a, self.b = M.Square().shift(0.3 * M.RIGHT), M.Triangle().shift(0.4 * M.LEFT)
            self.bys, self.x, self.y, self.z = M.Circle(), M.Dot(M.UP), M.Dot(M.DOWN), M.Dot(M.LEFT)
            self.p, self.q = M.Square().shift(M.LEFT), M.Triangle().shift(0.5 * M.RIGHT)
            self.g = M.VGroup(self.p, self.q)
            self.t = M.Star()
            self.names = {id(v): k for k, v in vars(self).items() if isinstance(v, M.VMobject) and v.has_points()}
            self.add(self.bys)
            for k, p in enumerate(body(self)):
                self.k = k
                if p == "wait":
                    self.wait(0.5)
                elif callable(p):
                    p()
                else:
                    self.play(*p)
            frames.append(["after", None, self.drawn()])

    S().render()
    out[name] = frames


def on(*names):
    return lambda s: s.add(*[getattr(s, n) for n in names])


SHAPES = {
    # L1: a non-introducer's mobject not in the scene's family is added on top at its play's begin
    "first": lambda s: ["wait", [M.FadeOut(s.a)]],
    "whole": lambda s: [[M.FadeOut(s.g)]],
    "alone": lambda s: [[M.FadeOut(s.q)]],
    "uncreate": lambda s: [[M.Uncreate(s.a)]],
    "fadetransform": lambda s: [[M.FadeTransform(s.a, s.t)]],
    "same_play": lambda s: [on("x", "y")(s), [M.FadeOut(s.a), M.Indicate(s.x)]][1:],
    # L2: what is on stays where it is
    "on_already": lambda s: [on("x", "y", "z")(s), [M.Indicate(s.x)]][1:],
    "intro_on": lambda s: [on("x", "y")(s), [M.FadeIn(s.x)]][1:],
    # L3: an owner or a group is added whole and lifts its members
    "partly": lambda s: [on("p", "x")(s), [M.FadeOut(s.g)]][1:],
    "group_lift": lambda s: [on("x", "y", "z")(s), [M.AnimationGroup(M.Indicate(s.x), M.Indicate(s.y))]][1:],
    "member_then_owner": lambda s: [[M.Indicate(s.p)], [M.FadeOut(s.g)]],
    # L4: inside a group, the group's play adds a nested remover's subject at its begin
    "succession": lambda s: [[M.Succession(M.Wait(0.5), M.FadeOut(s.a))]],
    "lagged": lambda s: [[M.LaggedStart(M.FadeOut(s.a), M.FadeOut(s.b), lag_ratio=1.0)]],
    # L5: a removed object acted on again comes back on top and stays
    "readd": lambda s: [on("x", "y")(s), [M.FadeOut(s.x)], [M.Indicate(s.x)], "wait"][1:],
    # L6: an earlier play's add holds until a removal
    "earlier": lambda s: [[M.Indicate(s.a)], [M.FadeOut(s.a)]],
    "owner_then_member": lambda s: [[M.Indicate(s.g)], [M.FadeOut(s.p)], "wait"],
    # the third read's other kinds, after an earlier play's subject that is a member of the
    # removed owner: a removal or a replacement in between; TransformFromCopy's source; a
    # remover whose interval holds no frame
    "member_removed_then_owner": lambda s: [[M.Indicate(s.p)], lambda: s.remove(s.p), [M.FadeOut(s.g)]],
    "member_replaced_then_owner": lambda s: [[M.Indicate(s.p)], [M.ReplacementTransform(s.p, s.t)],
                                             [M.FadeOut(s.g)]],
    "copy_source_then_owner": lambda s: [[M.TransformFromCopy(s.p, s.t)], [M.FadeOut(s.g)]],
    "no_frame_remover": lambda s: [[M.Indicate(s.x)], [M.FadeOut(s.a, run_time=0.05)], "wait"],
    # a high read's repros (C3 AD17 stage C): a remover shorter than a frame after a Parallel, after
    # a remover of the same object, and after a clean-up's introduction; one play's animations of
    # unequal run times; a fade's copy beside an introduction; a replacement in the foreground
    "short_after_parallel": lambda s: [on("x", "y")(s), [M.Indicate(s.x), M.Indicate(s.y)],
                                       [M.FadeOut(s.z, run_time=0.05)], "wait"][1:],
    "short_then_remover": lambda s: [[M.FadeOut(s.z, run_time=0.05)], [M.FadeOut(s.z)], "wait"],
    "replaced_then_short": lambda s: [on("x")(s), [M.ReplacementTransform(s.x, s.z)],
                                      [M.FadeOut(s.z, run_time=0.05)], "wait"][1:],
    "unequal_introductions": lambda s: [[M.FadeIn(s.x), M.FadeIn(s.y, run_time=0.5), M.FadeIn(s.z)]],
    "short_introduction_and_remover": lambda s: [on("y", "z")(s), [M.FadeIn(s.x, run_time=0.5),
                                                                   M.FadeOut(s.y, s.z)]][1:],
    "fade_copy_and_introduction": lambda s: fade_copy(s),
    "foreground_replaced": lambda s: foreground_replaced(s),
    # the oracle's s15 (C3 AD17 stage C): a Parallel nested in a Parallel, which the release writes
    # as the structural `AnimationGroup(group=Group())`: its play adds that empty group, not the
    # Indicate's subject a play before took off
    "nested_parallel": lambda s: [on("x", "y")(s), [M.FadeOut(s.x)],
                                  [M.AnimationGroup(M.Indicate(s.x), M.Wait(1), group=M.Group(),
                                                    suspend_mobject_updating=False), M.Wait(1)],
                                  "wait"][1:],
    # the oracle's s15q pair: a Sequential nested in a Parallel, which the release writes as the
    # structural `Succession(group=Group())`, its subject's play first or after a Wait
    "seq_in_parallel": lambda s: [on("x", "y")(s), [M.FadeOut(s.x)],
                                  [M.Succession(M.Indicate(s.x), M.Wait(1), group=M.Group()), M.Wait(1)],
                                  "wait"][1:],
    "seq_in_parallel_later": lambda s: [on("x", "y")(s), [M.FadeOut(s.x)],
                                        [M.Succession(M.Wait(1), M.Indicate(s.x), group=M.Group()), M.Wait(1)],
                                        "wait"][1:],
}


def fade_copy(s):
    s.add(s.a)
    ft = M.FadeTransform(s.a, s.t)
    s.names[id(ft.mobject[1])] = "t'"  # the copy of the target the fade plays
    return [[ft, M.FadeIn(s.b)]]


def foreground_replaced(s):
    s.add_foreground_mobjects(s.x, s.y)
    s.add(s.p)
    return [[M.ReplacementTransform(s.x, s.z)], [M.Indicate(s.y)]]


for name, body in SHAPES.items():
    run(name, body)
json.dump(out, open(sys.argv[1], "w"), separators=(",", ":"))
