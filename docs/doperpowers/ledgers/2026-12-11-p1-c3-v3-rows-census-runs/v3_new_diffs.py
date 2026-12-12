"""Pinned-Manim runs of the scenes behind the 17 compiles that C3 V3's model newly decides
and that draw differently from the tree (`new_diffs.out`, the census records at ebf194ade). Pattern of
`python/palladion/timeline/tests/listcensus/manim_hand.py`: the drawn order (family members
with points, each at its last entry, as Manim's camera draws) at each play's start and end,
and after each `Scene.add` between plays. A member with zero fill and stroke opacity is marked `(transparent)`. A drawn member with no name is printed as
`copy(X)` when its points equal named X's (a copy Manim's animation made), else `~Type`.
`list` lines print the top-level `scene.mobjects` (with pointless members too)."""
import numpy as np
import manim as M
from manim.utils.iterables import remove_list_redundancies

M.config.dry_run = True
M.config.disable_caching = True
M.config.verbosity = "ERROR"
M.config.progress_bar = "none"


def label(scene, f):
    names = scene.names
    if id(f) in names:
        return names[id(f)]
    for k, v in scene.objs.items():
        if v.has_points() and len(v.points) == len(f.points) and np.allclose(v.points, f.points, atol=1e-6):
            return f"copy({k})"
    return f"~{type(f).__name__}"


def drawn(scene):
    fam = remove_list_redundancies([f for m in scene.mobjects for f in m.get_family()])
    def clear(f):  # a member drawn with zero fill and zero stroke opacity paints nothing
        try:
            return not np.any(f.get_fill_opacities()) and not np.any(f.get_stroke_opacities())
        except AttributeError:
            return False
    return [label(scene, f) + ("(transparent)" if clear(f) else "") for f in fam if f.has_points()]


def toplist(scene):
    def nm(m):
        return scene.names.get(id(m), f"~{type(m).__name__}")
    return [f"{nm(m)}[{', '.join(nm(s) for s in m.get_family()[1:])}]" if m.submobjects else nm(m)
            for m in scene.mobjects]


def run(title, build, fps=30, show_list=False):
    out = []
    M.config.frame_rate = fps

    class S(M.Scene):
        def begin_animations(self):
            super().begin_animations()
            out.append(("start", drawn(self)) + ((toplist(self),) if show_list else ()))

        def construct(self):
            self.names, self.objs = {}, {}

            def named(**kw):
                for k, v in kw.items():
                    self.names[id(v)] = k
                    self.objs[k] = v
                return kw.values()

            for i, item in enumerate(build(self, named)):
                if item[0] == "add":
                    self.add(*item[1])
                    out.append((f"after add", drawn(self)) + ((toplist(self),) if show_list else ()))
                    continue
                self.play(*item)
                out.append(("end", drawn(self)) + ((toplist(self),) if show_list else ()))

    S().render()
    M.config.frame_rate = 30
    print(title)
    for e in out:
        print("   ", *e)
    print()


# -- E0: test_transform_fade::test_a_fade_delayed_in_a_lagged_group_..._builds (first=True)
def lagged_fade(s, named):
    a, b, o = named(a=M.Square(), b=M.Circle(), o=M.Triangle())
    s.add(a, o)
    yield [M.LaggedStart(M.FadeTransform(a, b), o.animate.shift(M.RIGHT), lag_ratio=0.5)]
    yield [M.Wait(1 / 30)]
run("E0 add(a, o); LaggedStart(FadeTransform(a, b), o.animate.shift(RIGHT)); Wait"
    "  [census: a=Square#8485, o=Triangle#4684, copy(b)=f.target.0]", lagged_fade)


# -- E1: test_transform_morph::test_the_target_is_read_where_it_stands_at_the_morphs_end
def morph_beside_move(group):
    def build(s, named):
        a, b = named(a=M.Square(side_length=1.5).shift([-1.5, 0, 0]), b=M.Circle(radius=0.75).shift([0, 0.5, 0]))
        s.add(a)
        yield [M.Wait(1 / 30)]
        rt, mv = M.ReplacementTransform(a, b, run_time=0.5), b.animate(run_time=0.5).shift(M.RIGHT)
        yield [M.AnimationGroup(rt, mv)] if group else [rt, mv]
        yield [M.Wait(1 / 30)]
    return build
run("E1 add(a); Wait; play(ReplacementTransform(a, b), b.animate.shift(RIGHT)); Wait"
    "  [census: a=m.morph]", morph_beside_move(False))
run("E1' the same, the pair as one AnimationGroup (the golden generator's form)", morph_beside_move(True))


# -- E3: test_transform_kin::test_a_lagged_morph_into_a_target_faded_in_before_builds...
def faded_target(s, named):
    a, b, o = named(a=M.Square(), b=M.Circle(), o=M.Triangle())
    s.add(a, o)
    yield [M.FadeIn(b, run_time=1 / 30)]
    yield [M.LaggedStart(o.animate.shift(M.RIGHT), M.ReplacementTransform(a, b), lag_ratio=0.5)]
    yield [M.Wait(1 / 30)]
run("E3 add(a, o); FadeIn(b); LaggedStart(o.animate.shift(RIGHT), ReplacementTransform(a, b)); Wait"
    "  [census: a=m.morph]", faded_target)


# -- E5: test_transform_matching::test_a_mapped_target_piece_moved_before_..._builds (back=True)
def matching(s, named):
    sq, t = M.Square(), M.Triangle()
    a, b = M.VGroup(sq, t), M.VGroup(M.Square(2.0), M.RegularPolygon(5))
    named(s_=sq, t=t, a=a, b=b, b0=b[0], b1=b[1])
    s.add(a, b[1])
    yield [b[1].animate(run_time=1 / 30).shift(M.RIGHT)]
    yield [b[1].animate(run_time=1 / 30).shift(-M.RIGHT)]
    key = M.TransformMatchingShapes.get_mobject_key
    yield [M.TransformMatchingShapes(a, b, key_map={key(t): key(b[1])})]
    yield [M.Wait(1 / 30)]
run("E5 add(VGroup(s_, t), b1); b1.animate x2; TransformMatchingShapes(a, b, key_map={t: b1}); Wait"
    "  [census: b1=RegularPolygon#900, t=Triangle#4684, s_ (morphs into b0)=t.morph, copy(b1)=t.part.0.target.0]",
    matching, show_list=True)


# -- E2/E4/E14/E15: test_owners moved_after, its remedy VGroup(t, r).animate.shift(UP)
def moved_after(s, named):
    p, r, t, d = named(p=M.Square(), r=M.Circle().shift(3 * M.RIGHT), t=M.Triangle().shift(2 * M.UP + 3 * M.LEFT),
                       d=M.Dot())
    g = M.VGroup(p, r)
    named(g=g)
    s.add(g, d)
    yield [M.ReplacementTransform(p, t)]
    yield [M.VGroup(t, r).animate.shift(M.UP)]
run("E2 add(VGroup(p, r), d); ReplacementTransform(p, t); VGroup(t, r).animate.shift(UP)"
    "  [census: d=Dot#2686]", moved_after, show_list=True)


# -- E6: test_composition::test_a_member_a_stopped_succession_never_reaches_begins_only_at_its_end
def corners(x, y, side=1.0):
    return M.VMobject().set_points_as_corners(
        [[x, y, 0], [x + side, y, 0], [x + side, y + side, 0], [x, y + side, 0], [x, y, 0]])

def stopped_fade(s, named):
    a, b, c = named(a=corners(0, 0), b=corners(0, 3), c=corners(0, -3))
    s.add(a, b, c)
    yield [M.Succession(a.animate.shift(M.RIGHT), b.animate.shift(M.RIGHT), M.FadeIn(c), rate_func=lambda p: p / 2)]
run("E6 add(a, b, c); Succession(a.animate, b.animate, FadeIn(c), rate p/2) at 10 fps"
    "  [census by node order: a=VMobject#8404, b=#8832, c=#2478]", stopped_fade, fps=10, show_list=True)


# -- E11/E12: test_composition::test_a_stopped_succession_suspends_each_member_over_its_own_window
def stopped_updater(s, named):
    a = corners(0, 0).set_fill(M.RED, opacity=1.0).set_stroke(width=0)
    b = corners(3, 0).set_fill(M.BLUE, opacity=1.0).set_stroke(width=0)
    a.add_updater(lambda m: m.next_to(b, M.UP))
    d = corners(0, -3)
    named(a=a, b=b, d=d)
    s.add(a, b, d)
    yield [M.Succession(b.animate.shift(1.5 * M.RIGHT), d.animate.shift(M.RIGHT), a.animate.set_fill(opacity=1.0),
                        rate_func=lambda p: p / 2)]
run("E11 add(a, b, d), a follows b; Succession(b.animate, d.animate, a.animate.set_fill, rate p/2) at 10 fps"
    "  [census by node order: a=VMobject#8404, b=#8832, d=#2478]", stopped_updater, fps=10, show_list=True)


# -- E7/E8: test_owners row 7
def row7(s, named):
    p, r, t = named(p=M.Square(), r=M.Circle(), t=M.Triangle())
    g = M.VGroup(p, r)
    named(g=g)
    yield [M.ReplacementTransform(p, t)]
    yield ("add", [g])
    yield [M.FadeOut(g)]
run("E7 (empty); ReplacementTransform(p, t); self.add(VGroup(p, r)); FadeOut(g)"
    "  [census: p=Square#8485, t=Triangle#4684, r=Circle#9700]", row7, show_list=True)


# -- E9/E10: test_timeline::test_an_animation_of_a_handle_that_draws_and_holds_nothing_records_nothing
def dummy(on_screen):
    def build(s, named):
        a, dm = named(a=M.Square(), dummy=M.VMobject())
        s.add(a, *([dm] if on_screen else []))
        yield [dm.animate.set_opacity(0.5).shift(M.RIGHT)]
        yield [M.AnimationGroup(dm.animate.set_color(M.RED), a.animate.shift(M.RIGHT))]
    return build
run("E9 on_screen=False: add(a); dummy.animate...; AnimationGroup(dummy.animate, a.animate)", dummy(False),
    show_list=True)
run("E10 on_screen=True: add(a, dummy); the same", dummy(True), show_list=True)


# -- E13: test_owners::test_three_branches_ordered_draw_manims_picture, remedy FadeOut(VGroup(r))
def three_branches(s, named):
    p, q, r, t = named(p=M.Square(), q=M.Circle(), r=M.Triangle(), t=M.Star())
    j, h = M.VGroup(r, t), M.VGroup(p, q)
    named(j=j, h=h)
    s.add(j, q)
    yield [M.Wait(1)]
    yield [M.Indicate(j, remover=True)]
    yield [M.Wait(2)]
    yield ("add", [j])
    yield [M.Wait(2)]
    yield ("add", [h])
    yield [M.ReplacementTransform(p, t)]
    yield [M.FadeOut(M.VGroup(r))]
run("E13 add(j=VGroup(r, t), q); Wait; Indicate(j, remover); Wait; add(j); Wait; add(h=VGroup(p, q)); "
    "ReplacementTransform(p, t); FadeOut(VGroup(r))  [census: p=Morph#2502]", three_branches, show_list=True)


# -- E16: test_transform_follow::test_both_named_differences_in_one_case
def follow(s, named):
    a = M.Square(side_length=1.5).shift([-1.5, -0.5, 0])
    b = M.Triangle().scale(1.4).shift([1.5, 0, 0])
    dot = M.Dot()
    named(a=a, b=b, dot=dot)
    dot.add_updater(lambda m: m.next_to(a, M.UP))
    s.add(a, dot)
    yield [M.Wait(1 / 30)]
    yield [M.ReplacementTransform(a, b, run_time=0.5), b.animate(run_time=0.5).shift(M.RIGHT)]
    yield [M.Wait(1 / 30)]
run("E16 add(a, dot), dot follows a; Wait; play(ReplacementTransform(a, b), b.animate.shift(RIGHT)); Wait"
    "  [census: a=m.morph]", follow)
