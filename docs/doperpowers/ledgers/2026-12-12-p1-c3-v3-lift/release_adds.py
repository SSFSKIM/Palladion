"""Pinned Manim: what a play puts on the scene at its begin (`Scene.add_mobjects_from_animations`,
introducers' `_setup_scene`) and where it paints. At every frame of every play: the drawn named
leaves in paint order (the scene's lists flattened, members with points, each at its first entry),
each with its stroke opacity; and after the last play, the same. Run by the pinned interpreter.
Usage: <pinned python> release_adds.py out.json"""
import json, sys
import manim as M
from manim.utils.iterables import remove_list_redundancies

M.config.dry_run = True; M.config.disable_caching = True; M.config.verbosity = "ERROR"; M.config.frame_rate = 10
out = {}

def run(name, body):
    frames = []
    class S(M.Scene):
        def drawn(self):
            fam = remove_list_redundancies([f for m in [*self.mobjects, *self.foreground_mobjects] for f in m.get_family()])
            return [[self.names[id(f)], round(float(f.get_stroke_opacity()), 3)] for f in fam
                    if f.has_points() and id(f) in self.names]
        def update_to_time(self, t):
            super().update_to_time(t)
            frames.append([self.k, self.drawn()])
        def construct(self):
            self.k = -1
            self.a, self.b = M.Square().shift(0.3 * M.RIGHT), M.Triangle().shift(LEFTISH)
            self.bys, self.x, self.y, self.z = M.Circle(), M.Dot(M.UP), M.Dot(M.DOWN), M.Dot(M.LEFT)
            self.p, self.q = M.Square().shift(M.LEFT), M.Triangle().shift(0.5 * M.RIGHT)
            self.g = M.VGroup(self.p, self.q)
            self.t = M.Star()
            self.names = {id(v): k for k, v in vars(self).items() if isinstance(v, M.VMobject) and v.has_points()}
            self.add(self.bys)
            plays = body(self)
            for k, p in enumerate(plays):
                self.k = k
                if p == "wait":
                    self.wait(0.5)
                else:
                    self.play(*p, run_time=1)
            self.k = "after"
            frames.append(["after", self.drawn()])
    S().render()
    out[name] = frames

LEFTISH = 0.4 * M.LEFT
# 1. a remover of what nothing showed: added on top at its play's begin, drawn going out
run("first", lambda s: ["wait", [M.FadeOut(s.a)]])
# 2. an earlier non-introducer play adds it; the remover finds it on
run("earlier", lambda s: [[M.Indicate(s.a)], [M.FadeOut(s.a)]])
# 3. an owner never shown removed whole; 4. one member of it removed alone
run("whole", lambda s: [[M.FadeOut(s.g)]])
run("alone", lambda s: [[M.FadeOut(s.q)]])
# 5. partly shown: p on, above it x; FadeOut of the owner g lifts p over x with q
def partly(s):
    s.add(s.p, s.x); return [[M.FadeOut(s.g)]]
run("partly", partly)
# 6. a remover as a Succession's second member: on from the Succession's begin, not its own
run("succession", lambda s: [[M.Succession(M.Wait(0.5), M.FadeOut(s.a))]])
# 7. lagged removers: every member's subject on from the group's begin
run("lagged", lambda s: [[M.LaggedStart(M.FadeOut(s.a), M.FadeOut(s.b), lag_ratio=1.0)]])
# 8. on already: Indicate of the lowest leaves the order; 9. a group of two lifts them over z
def on_already(s):
    s.add(s.x, s.y, s.z); return [[M.Indicate(s.x)]]
run("on_already", on_already)
def group_lift(s):
    s.add(s.x, s.y, s.z); return [[M.AnimationGroup(M.Indicate(s.x), M.Indicate(s.y))]]
run("group_lift", group_lift)
# 10. removed, then a non-introducer: back on, on top, and it stays on after
def readd(s):
    s.add(s.x, s.y); return [[M.FadeOut(s.x)], [M.Indicate(s.x)], "wait"]
run("readd", readd)
# 11. FadeTransform and Uncreate of what nothing showed
run("fadetransform", lambda s: [[M.FadeTransform(s.a, s.t)]])
run("uncreate", lambda s: [[M.Uncreate(s.a)]])
# 12. TransformFromCopy with neither shown: its mobject is the target
run("from_copy", lambda s: [[M.TransformFromCopy(s.a, s.t)]])
# 13. an introducer of what is on: not moved (FadeIn of x below y)
def intro_on(s):
    s.add(s.x, s.y); return [[M.FadeIn(s.x)]]
run("intro_on", intro_on)
# 14. a remover and an earlier-listed shape in one play: Indicate(x) with FadeOut(a), x below y
def same_play(s):
    s.add(s.x, s.y); return [[M.FadeOut(s.a), M.Indicate(s.x)]]
run("same_play", same_play)
# 15. the third read's first kind: an earlier play's subject is a member of the removed owner
run("member_then_owner", lambda s: [[M.Indicate(s.p)], [M.FadeOut(s.g)]])
def owner_then_member(s):  # the reverse: the owner's play first, then its member removed alone
    return [[M.Indicate(s.g)], [M.FadeOut(s.p)], "wait"]
run("owner_then_member", owner_then_member)
json.dump(out, open(sys.argv[1], "w"))
