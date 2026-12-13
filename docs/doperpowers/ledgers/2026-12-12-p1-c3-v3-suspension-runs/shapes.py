"""Pinned Manim CE 0.20.1, 10 fps: when an object's updating is suspended and resumed, per
drawn frame, in the shapes the suspension-span correction pins. Each tracked object carries
two updaters: a `dt` one (V5's pattern) and a follower of a tracker without `dt` (V3's), and
each logs the frames it is called on. A frame's row lists, per object, "x" where the dt
updater ran and "f" where the follower ran, "-" where neither did (suspended).
A holder is `AnimationGroup(Wait(n), group=obj)` (it suspends obj from its begin to its
finish); STRUCTURAL is a group that suspends and groups nothing (what Palladion's
Sequential/Parallel do). Waits after a play are rendered (frozen_frame=False).
Run: env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 \
  <pinned Manim CE 0.20.1 venv>/bin/python -P -s shapes.py > shapes.out"""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10
STRUCTURAL = dict(group=Group(), suspend_mobject_updating=False)


def holding(m, n):
    return AnimationGroup(Wait(n), group=m)


class S(Scene):
    def tracked(self, m, name, t):
        calls = self.calls

        def dt_up(mob, dt):
            calls.setdefault(name, set()).add("x")

        def follow(mob):
            calls.setdefault(name, set()).add("f")
            mob.set_opacity(t.get_value())

        m.add_updater(dt_up)
        m.add_updater(follow)
        return m

    def run(self, title, names, body):
        self.calls, rows, real = {}, [], self.renderer.render
        base = self.renderer.time

        def render(scene, time, moving):
            rows.append((self.renderer.time - base, {n: "".join(sorted(self.calls.get(n, ()))) or "-" for n in names}))
            self.calls.clear()
            real(scene, time, moving)

        self.renderer.render = render
        body()
        self.renderer.render = real
        print(f"{title}: {len(rows)} frames")
        for t, r in rows:
            print(f"  t {t:.1f}: " + " ".join(f"{n}={v}" for n, v in r.items()))
        self.remove(*self.mobjects)

    def construct(self):
        t = ValueTracker(0.5)

        # 1. On which family: a holder of the parent P suspends P and its members; a holder of one
        # member c1 (inside P on the scene) suspends c1 alone, P's own updater still runs.
        def one_a():
            c1, c2 = self.tracked(Square(), "c1", t), self.tracked(Circle(), "c2", t)
            P = self.tracked(VGroup(c1, c2), "P", t)
            self.add(P)
            self.play(holding(P, 1))
            self.wait(0.3, frozen_frame=False)
        self.run("1a holder of the parent P", ["P", "c1", "c2"], one_a)

        def one_b():
            c1, c2 = self.tracked(Square(), "c1", t), self.tracked(Circle(), "c2", t)
            P = self.tracked(VGroup(c1, c2), "P", t)
            self.add(P)
            self.play(holding(c1, 1))
            self.wait(0.3, frozen_frame=False)
        self.run("1b holder of the member c1", ["P", "c1", "c2"], one_b)

        # 2. A later begin after a finish, one object, one play: a Succession and a lagged group.
        def two(form):
            def body():
                e = self.tracked(Dot(), "e", t)
                self.add(e)
                parts = (holding(e, 0.5), Wait(0.3), holding(e, 0.5))
                g = (Succession(*parts, **STRUCTURAL) if form == "Succession"
                     else AnimationGroup(*parts, lag_ratio=1, **STRUCTURAL))
                self.play(g)
                self.wait(0.3, frozen_frame=False)
            return body
        self.run("2 later begin after a finish (Succession)", ["e"], two("Succession"))
        self.run("2 later begin after a finish (lagged group)", ["e"], two("lagged"))

        # 3./4. Two holders in one play: 2 s from 0, and 1 s from 0.5 s in a branch (V5's example).
        def three(form):
            def body():
                e = self.tracked(Dot(), "e", t)
                self.add(e)
                later = (Succession(Wait(0.5), holding(e, 1), **STRUCTURAL) if form == "Succession"
                         else AnimationGroup(Wait(0.5), holding(e, 1), lag_ratio=1, **STRUCTURAL))
                self.play(holding(e, 2), later)
                self.wait(0.3, frozen_frame=False)
            return body
        self.run("3 Succession hand-off beside a 2 s holder", ["e"], three("Succession"))
        self.run("4 lagged group beside a 2 s holder", ["e"], three("lagged"))

        # 5. A plain play of several run times, both holding e.
        def five():
            e = self.tracked(Dot(), "e", t)
            self.add(e)
            self.play(holding(e, 2), holding(e, 1))
            self.wait(0.3, frozen_frame=False)
        self.run("5 plain play: holders of 2 s and 1 s", ["e"], five)

        # 5b. The same, the shorter holder of a member only.
        def five_b():
            c1 = self.tracked(Square(), "c1", t)
            P = self.tracked(VGroup(c1), "P", t)
            self.add(P)
            self.play(holding(P, 2), holding(c1, 1))
            self.wait(0.3, frozen_frame=False)
        self.run("5b plain play: P held 2 s, c1 held 1 s", ["P", "c1"], five_b)

        # 3b./4b. Each form alone beside a 2 s Wait (no other holder): when the holder begins and
        # when it resumes the object, the holder the last member of its Succession.
        def alone(form):
            def body():
                e = self.tracked(Dot(), "e", t)
                self.add(e)
                parts = (Wait(0.5), holding(e, 1))
                g = (Succession(*parts, **STRUCTURAL) if form == "Succession"
                     else AnimationGroup(*parts, lag_ratio=1, **STRUCTURAL))
                self.play(g, Wait(2))
                self.wait(0.3, frozen_frame=False)
            return body
        self.run("3b Succession(Wait .5, holder 1) beside Wait 2", ["e"], alone("Succession"))
        self.run("4b lagged group(Wait .5, holder 1) beside Wait 2", ["e"], alone("lagged"))

        # 6. Families at a Succession's finish while another holder still plays.
        def six(outer, inner):
            def body():
                c1 = self.tracked(Square(), "c1", t)
                P = self.tracked(VGroup(c1), "P", t)
                self.add(P)
                obj = {"P": P, "c1": c1}
                self.play(holding(obj[outer], 2), Succession(holding(obj[inner], 1), **STRUCTURAL))
                self.wait(0.3, frozen_frame=False)
            return body
        self.run("6a P held 2 s; c1 held 1 s in a Succession", ["P", "c1"], six("P", "c1"))
        self.run("6b c1 held 2 s; P held 1 s in a Succession", ["P", "c1"], six("c1", "P"))

        # 7. A group as a Succession member (a Parallel inside a Sequential): its leaves finish at
        # the group's end (the hand-off), not their own.
        def seven():
            e = self.tracked(Dot(), "e", t)
            self.add(e)
            self.play(Succession(AnimationGroup(holding(e, 0.5), Wait(1), **STRUCTURAL), Wait(0.5), **STRUCTURAL))
            self.wait(0.3, frozen_frame=False)
        self.run("7 Succession(group(holder .5, Wait 1), Wait .5)", ["e"], seven)

        # 8. One instant, two branches: a hand-off that finishes a holder and one that begins one.
        def eight(first):
            def body():
                e = self.tracked(Dot(), "e", t)
                self.add(e)
                ends = Succession(holding(e, 1), Wait(1), **STRUCTURAL)
                begins = Succession(Wait(1), holding(e, 1), **STRUCTURAL)
                self.play(*((ends, begins) if first == "ends" else (begins, ends)))
                self.wait(0.3, frozen_frame=False)
            return body
        self.run("8a at 1 s: finishing branch listed first", ["e"], eight("ends"))
        self.run("8b at 1 s: beginning branch listed first", ["e"], eight("begins"))

        # 9. V5's head-1 [pinned] and [pinned-overlap] in the release: `.at` inside a Parallel
        # is a Succession branch led by a Wait (Parallel(g(1).at(1), g(1).at(3)) and
        # Parallel(g(2).at(1), g(1).at(2))), then the test's Wait(0.5).
        def nine(pins, lengths):
            def body():
                e = self.tracked(Dot(), "e", t)
                self.add(e)
                self.play(*[Succession(Wait(p), holding(e, n), **STRUCTURAL) for p, n in zip(pins, lengths)])
                self.wait(0.5, frozen_frame=False)
            return body
        self.run("9a [pinned]: holders 1 s at 1 s and 1 s at 3 s", ["e"], nine([1, 3], [1, 1]))
        self.run("9b [pinned-overlap]: holders 2 s at 1 s and 1 s at 2 s", ["e"], nine([1, 2], [2, 1]))


S().render()
