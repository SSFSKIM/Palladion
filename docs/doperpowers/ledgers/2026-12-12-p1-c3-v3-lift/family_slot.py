"""Pinned Manim CE 0.20.1: under, VGroup(a0, a1), over on the scene; a ReplacementTransform of a
new VGroup(a0, a1) into VGroup(b0, b1, b2). The drawn order (scene family, members with points)
at chosen frames of the play, by name."""
from manim import *
config.dry_run = True; config.progress_bar = "none"; config.verbosity = "ERROR"; config.frame_rate = 30
class S(Scene):
    def construct(self):
        under, over = Square(), Triangle()
        a0, a1, b0, b1, b2 = Square(1.0), Circle(), Triangle(), Circle(radius=0.3), Square(0.4)
        names = {id(m): k for m, k in ((under, "under"), (over, "over"), (a0, "a0"), (a1, "a1"), (b0, "b0"), (b1, "b1"), (b2, "b2"))}
        self.add(under, VGroup(a0, a1), over)
        frames = []
        def drawn(label):
            fam = [m for m in self.get_mobject_family_members() if m.has_points()]
            print(label, [names.get(id(m), type(m).__name__) for m in fam])
        orig = self.update_mobjects
        k = {"n": 0}
        def upd(dt):
            orig(dt); k["n"] += 1
            if k["n"] in (1, 15, 29): drawn(f"play frame {k['n']}")
        self.update_mobjects = upd
        drawn("before")
        self.play(ReplacementTransform(VGroup(a0, a1), VGroup(b0, b1, b2)))
        drawn("after")
S().render()
