"""The remover head's review repros (c3/v1-remover-restore, the review of 4ef8b4505), and where the
restore at the clean-up stands against other writes there. What the release draws of the faded object
`x` on every frame: its fill opacity, its centre, and whether it is on the scene; where named, the
centre of `y` (another animated object) or of `f` (a follower). Each scene ends with a 0.1 s play of
another object (its first frame is what the clean-up left); 30 fps, on the frame grid. `x` is a
Square with fill opacity 1, on the scene from the start.
  1  AnimationGroup(Succession(FadeOut(x, .2), Wait(.4)), Succession(Wait(.3), FadeIn(x, .2)))
     (the SDK's Parallel(Succession(...), Sequential(Wait(.3), FadeIn(x, .2))) in one play);
  2  AnimationGroup(Succession(FadeOut(x, .2), Wait(.2)), Wait(.45)), then a play of FadeIn(x, .2);
  2e AnimationGroup(Succession(FadeOut(x, .2), Wait(.2)), Wait(.7)): the clean-up the elastic case
     stretches to (the SDK's group of run_time (0.4, None) pinned to end at 0.7 s);
  3  the follower scene (remover_follower.py) with FadeOut(sq, shift=UP): sq follows b, f follows sq;
  4  Succession(AnimationGroup(FadeOut(x, .2), y.animate(run_time=.2).shift(UP),
     rate_func=there_and_back), Wait(.2));
  5  Succession(FadeOut(x, .2), Wait(.1), Rotate(x, PI/2, run_time=.2));
  6  AnimationGroup(AnimationGroup(Succession(FadeOut(x, .2), Wait(.2))), Wait(.6));
  7  Succession(Succession(FadeOut(x, .2), Wait(.2), rate_func=lambda t: .25 * t), Wait(.2));
  8  Succession(Wait(.01), Wait(.001), FadeOut(x, run_time=.001), Wait(.2)).
Where the restore stands among other writes at the clean-up:
  E1 Succession(FadeOut(x, .2, shift=UP), Wait(.2)), then a play of FadeIn(x, .2) starting at the
     clean-up: it begins from the restored x;
  E2 Succession(FadeOut(x, .2, shift=UP), Wait(.2)), then self.add(x): x drawn as restored;
  E3 AnimationGroup(Succession(FadeOut(x, .2), Wait(.2)), Succession(Wait(.2),
     x.animate(run_time=.2).set_fill(opacity=.3))), then self.add(x): a write of x's fill opacity
     ending at the clean-up; and E3r, the two listed the other way;
  E4 Succession(FadeOut(x, .2), x.animate(run_time=.2).set_fill(opacity=.3), FadeOut(x, .2), Wait(.2)),
     then self.add(x): two restores of x at one clean-up, in member order;
  E5 Succession(FadeOut(x, .2, shift=UP), Wait(.2)), then self.add(x) and a play of
     x.animate(run_time=.2).shift(RIGHT) starting at the clean-up: it begins from the restored x;
  E6 AnimationGroup(Succession(FadeOut(x, .2), Wait(.2)), Succession(Wait(.2), FadeIn(x, .2))), then
     self.add(x): a write of x's opacity in another branch, ending at the clean-up.
What a remover's begin copy holds (its restore, seen once x is added again after the clean-up):
  C1 Succession(x.animate(run_time=.2).set_fill(opacity=.5), FadeOut(x, .2), Wait(.2)), then
     self.add(x): an earlier member's write of the fill opacity ending where FadeOut begins;
  C2 AnimationGroup(Succession(x.animate(run_time=.2).set_fill(opacity=.5), Wait(.4)),
     Succession(Wait(.2), FadeOut(x, .2), Wait(.2))), then self.add(x): a writer beside it, in
     another branch of its group, ending where it begins, listed first; C2r, listed second;
  C3 AnimationGroup(Succession(FadeOut(x, .2), Wait(.4)), Succession(Wait(.2), FadeOut(x, .2), Wait(.2))),
     then self.add(x): a write of x's opacity in another branch ending where the second FadeOut
     begins (its begin copy, the last restore at the clean-up).
Each `.animate` builder is built when the play is, as `play` builds it.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I removers_review.py"""
import tempfile
from manim import (Scene, Square, Circle, Dot, Triangle, Succession, AnimationGroup, Wait, FadeOut, FadeIn, Rotate,
                   there_and_back, PI, RIGHT, UP, tempconfig)

FPS = 30
r9 = lambda v: round(float(v), 9)  # noqa: E731


def fade_x(x, **kw):
    return FadeOut(x, run_time=0.2, **kw)


CASES = {
    "1": lambda s, x: s.play(Succession(fade_x(x), Wait(0.4)), Succession(Wait(0.3), FadeIn(x, run_time=0.2))),
    "2": lambda s, x: (s.play(AnimationGroup(Succession(fade_x(x), Wait(0.2)), Wait(0.45))),
                       s.play(FadeIn(x, run_time=0.2))),
    "2e": lambda s, x: s.play(AnimationGroup(Succession(fade_x(x), Wait(0.2)), Wait(0.7))),
    "4": lambda s, x: s.play(Succession(AnimationGroup(fade_x(x), s.y.animate(run_time=0.2).shift(UP),
                                                       rate_func=there_and_back), Wait(0.2))),
    "5": lambda s, x: s.play(Succession(fade_x(x), Wait(0.1), Rotate(x, PI / 2, run_time=0.2))),
    "6": lambda s, x: s.play(AnimationGroup(AnimationGroup(Succession(fade_x(x), Wait(0.2))), Wait(0.6))),
    "7": lambda s, x: s.play(Succession(Succession(fade_x(x), Wait(0.2), rate_func=lambda t: 0.25 * t), Wait(0.2))),
    "8": lambda s, x: s.play(Succession(Wait(0.01), Wait(0.001), FadeOut(x, run_time=0.001), Wait(0.2))),
    "E1": lambda s, x: (s.play(Succession(fade_x(x, shift=UP), Wait(0.2))), s.play(FadeIn(x, run_time=0.2))),
    "E2": lambda s, x: (s.play(Succession(fade_x(x, shift=UP), Wait(0.2))), s.add(x)),
    "E3": lambda s, x: (s.play(AnimationGroup(Succession(fade_x(x), Wait(0.2)),
                                              Succession(Wait(0.2), x.animate(run_time=0.2).set_fill(opacity=0.3)))),
                        s.add(x)),
    "E3r": lambda s, x: (s.play(AnimationGroup(Succession(Wait(0.2), x.animate(run_time=0.2).set_fill(opacity=0.3)),
                                               Succession(fade_x(x), Wait(0.2)))), s.add(x)),
    "E4": lambda s, x: (s.play(Succession(fade_x(x), x.animate(run_time=0.2).set_fill(opacity=0.3), fade_x(x),
                                          Wait(0.2))), s.add(x)),
    "E5": lambda s, x: (s.play(Succession(fade_x(x, shift=UP), Wait(0.2))), s.add(x),
                        s.play(x.animate(run_time=0.2).shift(RIGHT))),
    "E6": lambda s, x: (s.play(AnimationGroup(Succession(fade_x(x), Wait(0.2)),
                                              Succession(Wait(0.2), FadeIn(x, run_time=0.2)))), s.add(x)),
    "C1": lambda s, x: (s.play(Succession(x.animate(run_time=0.2).set_fill(opacity=0.5), fade_x(x), Wait(0.2))),
                        s.add(x)),
    "C2": lambda s, x: (s.play(AnimationGroup(Succession(x.animate(run_time=0.2).set_fill(opacity=0.5), Wait(0.4)),
                                              Succession(Wait(0.2), fade_x(x), Wait(0.2)))), s.add(x)),
    "C2r": lambda s, x: (s.play(AnimationGroup(Succession(Wait(0.2), fade_x(x), Wait(0.2)),
                                               Succession(x.animate(run_time=0.2).set_fill(opacity=0.5), Wait(0.4)))),
                         s.add(x)),
    "C3": lambda s, x: (s.play(AnimationGroup(Succession(fade_x(x), Wait(0.4)),
                                              Succession(Wait(0.2), fade_x(x), Wait(0.2)))), s.add(x)),
}


def render(construct, read):
    rows = []

    class S(Scene):
        def construct(self):
            construct(self)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append(read(sc))
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    return rows


def centre(m):
    return tuple(r9(v) for v in m.get_center()[:2])


def read_x(sc):
    x = sc.x
    row = f"fill opacity {r9(x.get_fill_opacity())}, centre {centre(x)}, " \
          f"{'on' if x in sc.get_mobject_family_members() else 'off'}"
    return row + (f"; y centre {centre(sc.y)}" if getattr(sc, "y", None) is not None else "")


for name, play in CASES.items():
    def construct(self, play=play, name=name):
        x, z = Square().set_fill(opacity=1), Triangle().shift(3 * RIGHT)
        self.y = Circle(radius=0.3).shift(2 * RIGHT + UP) if name == "4" else None
        self.add(z, x, *([self.y] if self.y is not None else []))
        self.x = x
        play(self, x)
        self.play(z.animate.shift(UP), run_time=0.1)
    print(f"{name}:")
    for k, row in enumerate(render(construct, read_x)):
        print(f"  frame {k}: {row}")


def follower(self):
    b, sq, f, z = Circle(radius=0.5), Square().set_fill(opacity=1), Dot(), Triangle().shift(3 * RIGHT)
    sq.add_updater(lambda m: m.next_to(b, RIGHT))
    f.add_updater(lambda m: m.next_to(sq, RIGHT))
    self.add(z, b, sq, f)
    self.x, self.f = sq, f
    self.play(Succession(Wait(0.1), FadeOut(sq, shift=UP, run_time=0.2), Wait(0.1)), b.animate(run_time=0.4).shift(UP))
    self.play(z.animate.shift(UP), run_time=0.1)


print("3:")
for k, row in enumerate(render(follower, lambda sc: read_x(sc) + f"; f centre {centre(sc.f)}")):
    print(f"  frame {k}: {row}")
