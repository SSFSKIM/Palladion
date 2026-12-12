"""How many frames the release plays for a root child whose length the play, not a Succession's
last member, decides (the re-review's R1 and R2), and where the next play starts.
R1a: Succession(FadeIn(dot, 1 s), rate_func=2t) (its last member finishes at frame 15 of the
1 s play), then wait(0.5), then a 0.2 s play: the frames each takes, and the dot's opacity.
R1b: Succession(Wait(125 * (1/30))), then a 0.2 s play: the frames the Succession's play takes.
R2: ChangeSpeed(Succession(FadeIn(a, 0.5), Wait(0.5)), speedinfo={0: 2}), then a 0.2 s play:
the ChangeSpeed's run time, the frames its play takes, and a's opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I play_length.py"""
import tempfile
from manim import Scene, Dot, Square, Succession, FadeIn, Wait, ChangeSpeed, RIGHT, tempconfig

FPS = 30


def run(build):
    marks, rows = [], []

    class S(Scene):
        def construct(self):
            build(self, lambda label: marks.append((label, len(rows))))
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            for _ in range(num_frames):
                rows.append(getattr(sc, "read", lambda: None)())
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    marks.append(("end", len(rows)))
    return marks, rows


def r1a(sc, mark):
    dot, c = Dot(), Square()
    sc.add(c)
    sc.read = lambda: round(float(dot.get_fill_opacity()), 9)
    mark("Succession(FadeIn(dot, 1), rate_func=2t)"); sc.play(Succession(FadeIn(dot, run_time=1), rate_func=lambda t: 2 * t))
    mark("wait(0.5)"); sc.wait(0.5)
    mark("c.animate.shift(RIGHT), 0.2 s"); sc.play(c.animate.shift(RIGHT), run_time=0.2)


def r1b(sc, mark):
    c = Square()
    sc.add(c)
    g = Succession(Wait(125 * (1 / 30)))
    print(f"  R1b: Succession(Wait(125 * (1/30))).run_time = {g.run_time!r}")
    mark("Succession(Wait(125 * (1/30)))"); sc.play(g)
    mark("c.animate.shift(RIGHT), 0.2 s"); sc.play(c.animate.shift(RIGHT), run_time=0.2)


def r2(sc, mark):
    a, c = Dot(), Square()
    sc.add(c)
    sc.read = lambda: round(float(a.get_fill_opacity()), 9)
    cs = ChangeSpeed(Succession(FadeIn(a, run_time=0.5), Wait(0.5)), speedinfo={0: 2})
    print(f"  R2: ChangeSpeed(...).run_time = {cs.run_time!r}")
    mark("ChangeSpeed(Succession(FadeIn(a, 0.5), Wait(0.5)), {0: 2})"); sc.play(cs)
    mark("c.animate.shift(RIGHT), 0.2 s"); sc.play(c.animate.shift(RIGHT), run_time=0.2)


for name, build in (("R1a", r1a), ("R1b", r1b), ("R2", r2)):
    print(f"{name}:")
    marks, rows = run(build)
    for (label, k), (_, k2) in zip(marks, marks[1:]):
        print(f"  {label}: frames {k} to {k2 - 1} ({k2 - k} frames)")
    if rows and rows[0] is not None:
        print("  opacity by frame: " + ", ".join(f"{k}: {v}" for k, v in enumerate(rows) if k < 36))
