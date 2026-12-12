"""Pinned-Manim runs of the census's classes in the suite's hand-written scenes (C3 AD17 stage
A): the drawn order (family members with points, each at its last entry, as Manim's camera
draws) after each play's start and end. Run by the pinned Manim's interpreter, outside the
tests (which never import Manim); `census.json`'s `manim_runs` holds what it printed."""
import manim as M
from manim.utils.iterables import remove_list_redundancies
M.config.dry_run = True
M.config.disable_caching = True
M.config.verbosity = "ERROR"

def drawn(scene, names):
    fam = remove_list_redundancies([f for m in scene.mobjects for f in m.get_family()])
    return [names[id(f)] for f in fam if id(f) in names and f.has_points()]

def run(title, build):
    out = []
    class S(M.Scene):
        def begin_animations(self):
            super().begin_animations(); out.append(("start", drawn(self, self.names)))
        def construct(self):
            self.names = {}
            def named(**kw):
                for k, v in kw.items(): self.names[id(v)] = k
                return kw.values()
            for anims in build(self, named):
                self.play(*anims); out.append(("end", drawn(self, self.names)))
    S().render()
    print(title); [print("   ", e) for e in out]

def entry_group(s, named):  # test_compile_hooks, test_prepare, test_warp_groups: a group's own entry
    a, b = named(a=M.Square(), b=M.Circle())
    s.add(a, b)
    yield [M.LaggedStart(M.Indicate(b), M.AnimationGroup(M.Indicate(a)))]
run("H1 a lagged group of two members on screen: the group's entry is added, each drawn at its last", entry_group)

def entry_vgroup(s, named):  # test_spring: a new VGroup of members on screen
    a, b, unit = named(a=M.Square(), b=M.Triangle(), unit=M.Square(side_length=0.25))
    s.add(M.VGroup(a, b), unit)
    yield [M.Indicate(M.VGroup(a))]
    yield [M.Indicate(M.VGroup(a, b))]
run("H2 an animation of a new VGroup of members on screen", entry_vgroup)

def target_family(s, named):  # test_transform_family: the target family's slot
    under, a0, a1, over, b0, b1, b2 = named(under=M.Square(), a0=M.Circle(), a1=M.Circle(), over=M.Square(),
                                            b0=M.Triangle(), b1=M.Triangle(), b2=M.Triangle())
    s.add(under, a0, a1, over)
    yield [M.ReplacementTransform(M.VGroup(a0, a1), M.VGroup(b0, b1, b2))]
run("H3 a replacement of a new VGroup of members on screen by a family", target_family)

def target_group_on(s, named):  # the same with the source group itself on screen
    under, a0, a1, over, b0, b1, b2 = named(under=M.Square(), a0=M.Circle(), a1=M.Circle(), over=M.Square(),
                                            b0=M.Triangle(), b1=M.Triangle(), b2=M.Triangle())
    g = M.VGroup(a0, a1)
    s.add(under, g, over)
    yield [M.ReplacementTransform(g, M.VGroup(b0, b1, b2))]
run("H3' the source group itself on screen: the target takes its slot", target_group_on)
