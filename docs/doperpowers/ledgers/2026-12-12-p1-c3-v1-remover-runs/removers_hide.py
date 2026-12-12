"""The hide-only remover cut (c3/v1-remover-hide): what the release draws of each named object on
every frame, for the owner shapes the cut is for and the review's repros it takes. Per object:
whether it is seen (on the scene, a paint opacity above 0, and an extent above 0), its fill and
stroke opacity, its width. 30 fps, on the frame grid; each scene ends with a 0.1 s play of another
object (its first frame is what the clean-up left).
  S34   S34_GiltCrisis's lap(): Succession of three ShowPassingFlash of distinct copies of three
        lines (time_width .6, linear, .2 s each), beside Indicate(down, .6) in one play;
  via   S07_StableName's via() on whole frames: Succession(FadeIn(d1, .1), MoveAlongPath(d1, leg1,
        .2, linear), FadeOut(d1, .1), FadeIn(d2, .1), MoveAlongPath(d2, leg2, .2, linear), Wait(.2),
        FadeOut(d2, .1));
  S08   S08_LenzDirection's shape: Circumscribe(sq, run_time=.5) beside a 1 s play of another
        object, in one play (the flash a Succession's last member, the play longer);
  keys  the review's P1-7 shape: Succession(FadeOut(x, .2), Wait(.1), FadeOut(y, .2), Wait(.2)).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I removers_hide.py"""
import tempfile
from manim import (Scene, Square, Circle, Dot, Line, Triangle, Succession, Wait, FadeOut, FadeIn, MoveAlongPath,
                   ShowPassingFlash, Indicate, Circumscribe, linear, LEFT, RIGHT, UP, DOWN, RED, tempconfig)

FPS = 30
r9 = lambda v: round(float(v), 9)  # noqa: E731


def render(construct):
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


def read(sc):
    fam = sc.get_mobject_family_members()
    out = []
    for name, m in sc.watch:
        fo, so = r9(m.get_fill_opacity()), r9(m.get_stroke_opacity())
        w = r9(max(m.width, m.height)) if len(m.points) else 0.0
        seen = m in fam and (fo > 1e-6 or so > 1e-6) and w > 1e-6
        out.append(f"{name} {'seen' if seen else 'unseen'} (fill {fo}, stroke {so}, extent {w})")
    return "; ".join(out)


def s34(self):
    arcs = [Line(LEFT, RIGHT).shift(k * UP) for k in range(3)]
    down = Square(0.5).shift(3 * LEFT)
    self.add(*arcs, down)
    flashes = [ShowPassingFlash(a.copy().set_stroke(RED, width=8), time_width=0.6, run_time=0.2, rate_func=linear)
               for a in arcs]
    self.watch = [(f"flash{k}", f.mobject) for k, f in enumerate(flashes)]
    self.play(Succession(*flashes), Indicate(down, run_time=0.6))


def via(self):
    web, svc, pod = Square(0.4).shift(3 * LEFT), Square(0.4), Square(0.4).shift(3 * RIGHT)
    self.add(web, svc, pod)
    d1, d2 = Dot().move_to(web.get_right()), Dot().move_to(svc.get_right())
    leg1, leg2 = Line(web.get_right(), svc.get_left()), Line(svc.get_right(), pod.get_left())
    self.watch = [("d1", d1), ("d2", d2)]
    self.play(Succession(FadeIn(d1, run_time=0.1), MoveAlongPath(d1, leg1, run_time=0.2, rate_func=linear),
                         FadeOut(d1, run_time=0.1), FadeIn(d2, run_time=0.1),
                         MoveAlongPath(d2, leg2, run_time=0.2, rate_func=linear), Wait(0.2),
                         FadeOut(d2, run_time=0.1)))


def s08(self):
    sq, other = Square(1), Circle(0.3).shift(3 * LEFT)
    self.add(sq, other)
    c = Circumscribe(sq, run_time=0.5)
    self.watch = [("frame", c.animations[0].mobject)]
    self.play(c, other.animate(run_time=1.0).shift(UP))


def keys(self):
    x, y = Square(0.5).set_fill(opacity=1), Square(0.5).set_fill(opacity=1).shift(2 * RIGHT)
    self.add(x, y)
    self.watch = [("x", x), ("y", y)]
    self.play(Succession(FadeOut(x, run_time=0.2), Wait(0.1), FadeOut(y, run_time=0.2), Wait(0.2)))


for name, play in {"S34": s34, "via": via, "S08": s08, "keys": keys}.items():
    def construct(self, play=play):
        z = Triangle().shift(3 * RIGHT + 2 * DOWN)
        self.add(z)
        play(self)
        self.play(z.animate.shift(UP), run_time=0.1)
    print(f"{name}:")
    for k, row in enumerate(render(construct)):
        print(f"  frame {k}: {row}")
