"""Pinned Manim: gen0434 as its owners' remedies leave it (before the silent remover's Add):
is x0, FadeTransform(x0, t4)'s source, drawn during that play?"""
import manim as M
M.config.dry_run = True; M.config.disable_caching = True; M.config.verbosity = "ERROR"; M.config.frame_rate = 30
seen = []
class S(M.Scene):
    def update_to_time(self, t):
        super().update_to_time(t)
        fam = [f for m in self.mobjects for f in m.get_family() if f.has_points()]
        seen.append((self.k, any(f is self.x0 for f in fam), round(float(self.x0.get_stroke_opacity()), 3)))
    def construct(self):
        x0, x1, x2, x3 = M.Square(), M.Triangle(), M.Square(), M.Triangle()
        t1, t3, t4, t6, t8 = M.Dot(), M.Dot(), M.Star(), M.Dot(), M.Star()
        g0 = M.VGroup(x1); t2 = M.VGroup(t3); t5 = M.VGroup(t6); t7 = M.VGroup(t8)
        self.x0 = x0
        self.add(g0)
        plays = [[M.ReplacementTransform(x1, t1)], [M.ReplacementTransform(M.VGroup(t1), t2)],
                 [M.AnimationGroup(M.FadeTransform(x0, t4), M.ReplacementTransform(M.VGroup(t1), t5))],
                 [M.FadeTransform(M.VGroup(t1), t7)], [M.TransformMatchingShapes(x3, x1)],
                 [M.TransformMatchingShapes(M.VGroup(t1), x3)]]
        for k, p in enumerate(plays):
            self.k = k
            self.play(*p)
S().render()
mid = [s for s in seen if s[0] == 2]
print("play 3 (the AnimationGroup with FadeTransform(x0, t4)): x0 drawn at", sum(1 for s in mid if s[1]), "of", len(mid),
      "frames; stroke opacity first/mid/last", mid[0][2], mid[len(mid)//2][2], mid[-1][2])
