"""When the release resumes updating an object a short Succession suspends (the review's finding 3), and
whether a short AnimationGroup holding such a Succession resumes it at the same frame. Each play: the item
beside a 1 s Indicate of another object (30 frames), then a 0.1 s play. `a` follows `b` by an updater
(Manim's always_redraw kind: next_to); a second object `d` carries a time-based updater (dt), the stepped kind.
Printed per case: the frames at which `a`'s own updater ran on `a` itself (not on a copy an animation made),
and the frames at which `d`'s dt updater ran on `d`, from frame 0 to the next play's first frame (30).
Items: Succession(Indicate(a, 0.2), Indicate(a, 0.2)); the same Succession as an AnimationGroup's member
beside FadeIn of another object (0.4 s); and, for reference, a lone Indicate(a, 0.4).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I resume.py"""
import tempfile
from manim import (Scene, Square, Circle, Triangle, Dot, Indicate, FadeIn, Succession, AnimationGroup, VGroup,
                   RIGHT, UP, tempconfig)

CASES = {
    "Succession(Indicate(a, 0.2), Indicate(a, 0.2))":
        lambda a, d, e: Succession(Indicate(VGroup(a, d), run_time=0.2), Indicate(VGroup(a, d), run_time=0.2)),
    "AnimationGroup(Succession(Indicate(a, 0.2), Indicate(a, 0.2)), FadeIn(e, 0.4))":
        lambda a, d, e: AnimationGroup(Succession(Indicate(VGroup(a, d), run_time=0.2),
                                                  Indicate(VGroup(a, d), run_time=0.2)), FadeIn(e, run_time=0.4)),
    "Indicate(a, 0.4)": lambda a, d, e: Indicate(VGroup(a, d), run_time=0.4),
}
for name, make in CASES.items():
    seen = {"a": [], "d": []}

    class S(Scene):
        def construct(self):
            a, b, d, e, z, c = Square(), Circle().shift(2 * RIGHT), Dot().shift(UP), Dot(), Triangle(), Square()
            a.add_updater(lambda m: (seen["a"].append(self.k) if m is a else None, m.next_to(b, UP)))
            d.add_updater(lambda m, dt: (seen["d"].append(self.k) if m is d else None, m.shift(dt * RIGHT)))
            self.add(a, b, d, z, c)
            self.k = None
            self.play(make(a, d, e), Indicate(z, run_time=1))
            self.play(c.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame; sc.frames = 0

        def add_frame(frame, num_frames=1):
            sc.frames += 1; sc.k = sc.frames; return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        orig_play = sc.play

        def play(*args, **kw):
            sc.k = sc.frames  # the play's first frame (0 for the first play)
            return orig_play(*args, **kw)
        sc.play = play
        sc.render()
    for who in ("a", "d"):
        frames = sorted({k for k in seen[who] if k is not None and k <= 30})
        print(f"{name}: {who}'s updater ran on {who} at frames {frames}")
