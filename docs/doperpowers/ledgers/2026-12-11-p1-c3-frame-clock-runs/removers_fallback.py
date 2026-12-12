"""The remover head's fallback shapes (c3/v1-remover-restore): a FadeOut that is a non-last
Succession member, followed in the Succession by a member that animates the same object. What
the release draws of the object on every frame: its fill opacity, its centre, and whether it is
on the scene. Each is one play, then a 0.1 s play of another object (its first frame is what the
clean-up left), on the frame grid at 30 fps:
  (a) Succession(FadeOut(x, 0.2), FadeIn(x, 0.2), Wait(0.1));
  (b) Succession(FadeOut(x, 0.2), x.animate(run_time=0.2).shift(UP), Wait(0.1)): a later member
      writing another property;
  (c) Succession(FadeOut(x, 0.2), x.animate(run_time=0.2).set_fill(opacity=0.3), Wait(0.1)): a later
      member writing the fill opacity alone.
x is a Square with fill opacity 1, on the scene from the start; each `.animate` builder is built
when the play is, as `play` builds it.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I removers_fallback.py"""
import tempfile
from manim import Scene, Square, Triangle, Succession, Wait, FadeOut, FadeIn, RIGHT, UP, tempconfig

FPS = 30
r9 = lambda v: round(float(v), 9)  # noqa: E731
CASES = {
    "(a) Succession(FadeOut(x, 0.2), FadeIn(x, 0.2), Wait(0.1))":
        lambda x: Succession(FadeOut(x, run_time=0.2), FadeIn(x, run_time=0.2), Wait(0.1)),
    "(b) Succession(FadeOut(x, 0.2), x.animate(run_time=0.2).shift(UP), Wait(0.1))":
        lambda x: Succession(FadeOut(x, run_time=0.2), x.animate(run_time=0.2).shift(UP), Wait(0.1)),
    "(c) Succession(FadeOut(x, 0.2), x.animate(run_time=0.2).set_fill(opacity=0.3), Wait(0.1))":
        lambda x: Succession(FadeOut(x, run_time=0.2), x.animate(run_time=0.2).set_fill(opacity=0.3), Wait(0.1)),
}
for title, make in CASES.items():
    rows = []

    class S(Scene):
        def construct(self):
            x, z = Square().set_fill(opacity=1), Triangle().shift(3 * RIGHT)
            self.add(z, x)
            self.x = x
            self.play(make(x))
            self.play(z.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            x = sc.x
            rows.append((r9(x.get_fill_opacity()), tuple(r9(v) for v in x.get_center()[:2]),
                         x in sc.get_mobject_family_members()))
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{title}:")
    for k, (op, c, on) in enumerate(rows):
        print(f"  frame {k}: fill opacity {op}, centre {c}, {'on' if on else 'off'}")
