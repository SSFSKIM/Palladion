"""A short leaf whose property a later-starting animation of the same play writes again (the
review's finding 2): what Manim draws per frame in each order of the play's animations.
Play: a 0.5 s leaf on `a` and a Succession(Wait(0.5), 0.5 s leaf on `a`) in one 1 s play (30
frames), listed leaf-first ("leaf, succ") and Succession-first ("succ, leaf"); then a 0.1 s
play of another object (its first frame is the play's end). Two property kinds: position
(a shift) and fill opacity; then across kinds (a shift, or a Rotate, then a fill
opacity change), to see whether the short leaf's end value hides only the property it
changes or everything its interpolation writes; then two leaves that set the position alone
(MoveAlongPath, and an UpdateFromAlphaFunc that moves it), then a fade of the fill
opacity, the property the leaf does not touch; then a gap: the leaf under an undecorated
f(t) = t (not clamped) or smooth (clamped), the later writer starting at 0.6 s (frame 18,
the hand-off), three frames after the leaf's end, for position and fill opacity (0.5 to
0.8, then 0.25). The gap's frames are 15-17, the hand-off 18, then 19 and 20. Each leaf is a Transform to a copy of `a` made when the play is
written, not `.animate`: two `.animate` builders on one object share its `target` in the
release (the second's `generate_target` replaces it), so both would move `a` to the last
target written, which is not the case this run asks about.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I later_writer.py"""
import tempfile
from manim import Scene, Square, Triangle, Succession, Transform, Rotate, MoveAlongPath, UpdateFromAlphaFunc, Line, ORIGIN, Wait, smooth, RIGHT, UP, tempconfig

FPS = 30
KINDS = {
    "position": (lambda a: Transform(a, a.copy().shift(RIGHT), run_time=0.5),
                 lambda a: Transform(a, a.copy().shift(UP), run_time=0.5),
                 lambda a: tuple(round(float(v), 9) for v in a.get_center()[:2])),
    "opacity": (lambda a: Transform(a, a.copy().set_fill(opacity=1.0), run_time=0.5),
                lambda a: Transform(a, a.copy().set_fill(opacity=0.25), run_time=0.5),
                lambda a: round(float(a.get_fill_opacity()), 9)),
    # across kinds: the short leaf shifts, the later one changes the fill opacity
    "shift, then opacity": (lambda a: Transform(a, a.copy().shift(RIGHT), run_time=0.5),
                            lambda a: Transform(a, a.copy().set_fill(opacity=0.25), run_time=0.5),
                            lambda a: (tuple(round(float(v), 9) for v in a.get_center()[:2]),
                                       round(float(a.get_fill_opacity()), 9))),
    # a leaf whose interpolation writes points alone (Rotate), then an opacity change
    "rotate, then opacity": (lambda a: Rotate(a, angle=1.0, run_time=0.5),
                             lambda a: Transform(a, a.copy().set_fill(opacity=0.25), run_time=0.5),
                             lambda a: (round(float(a.get_start()[0]), 9), round(float(a.get_fill_opacity()), 9))),
    # single-property leaves (they set the position alone), then a fade of the fill opacity
    "move along path, then opacity": (lambda a: MoveAlongPath(a, Line(ORIGIN, RIGHT), run_time=0.5),
                                      lambda a: Transform(a, a.copy().set_fill(opacity=0.25), run_time=0.5),
                                      lambda a: (tuple(round(float(v), 9) for v in a.get_center()[:2]),
                                                 round(float(a.get_fill_opacity()), 9))),
    "update from alpha (position), then opacity": (
        lambda a: UpdateFromAlphaFunc(a, lambda m, t: m.move_to(t * RIGHT), run_time=0.5),
        lambda a: Transform(a, a.copy().set_fill(opacity=0.25), run_time=0.5),
        lambda a: (tuple(round(float(v), 9) for v in a.get_center()[:2]), round(float(a.get_fill_opacity()), 9))),
    # a gap: the short leaf under an undecorated f(t) = t (not clamped) or smooth (clamped), the later writer
    # from 0.6 s (frame 18, three frames after the leaf's end), 0.4 s long; position and fill opacity
    "gap, position, f(t) = t": (lambda a: Transform(a, a.copy().shift(RIGHT), run_time=0.5, rate_func=lambda t: t),
                                lambda a: Transform(a, a.copy().shift(UP), run_time=0.4),
                                lambda a: tuple(round(float(v), 9) for v in a.get_center()[:2]), 0.6),
    "gap, position, smooth": (lambda a: Transform(a, a.copy().shift(RIGHT), run_time=0.5, rate_func=smooth),
                              lambda a: Transform(a, a.copy().shift(UP), run_time=0.4),
                              lambda a: tuple(round(float(v), 9) for v in a.get_center()[:2]), 0.6),
    "gap, opacity, f(t) = t": (lambda a: Transform(a, a.copy().set_fill(opacity=0.8), run_time=0.5,
                                                   rate_func=lambda t: t),
                               lambda a: Transform(a, a.copy().set_fill(opacity=0.25), run_time=0.4),
                               lambda a: round(float(a.get_fill_opacity()), 9), 0.6),
    "gap, opacity, smooth": (lambda a: Transform(a, a.copy().set_fill(opacity=0.8), run_time=0.5, rate_func=smooth),
                             lambda a: Transform(a, a.copy().set_fill(opacity=0.25), run_time=0.4),
                             lambda a: round(float(a.get_fill_opacity()), 9), 0.6),
}
for kind, (first, later, read, *wait) in KINDS.items():
    gap = wait[0] if wait else 0.5
    for order in ("leaf, succ", "succ, leaf"):
        rows = []

        class S(Scene):
            def construct(self):
                a, z = Square().set_fill(opacity=0.5), Triangle()
                self.add(a, z)
                self.a = a
                leaf, succ = first(a), Succession(Wait(gap), later(a))
                self.play(*((leaf, succ) if order == "leaf, succ" else (succ, leaf)))
                self.play(z.animate.shift(UP), run_time=0.1)
        with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
                "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
                "verbosity": "ERROR", "progress_bar": "none"}):
            sc = S(); r = sc.renderer; orig = r.add_frame

            def add_frame(frame, num_frames=1):
                rows.append(read(sc.a)); return orig(frame, num_frames=num_frames)
            r.add_frame = add_frame
            sc.render()
        print(f"{kind} [{order}]:")
        for k, v in enumerate(rows):
            if k in ((0, 7, 14, 15, 16, 17, 18, 19, 20, 29, 30, 31) if wait else (0, 1, 7, 14, 15, 16, 20, 29, 30, 31)):
                print(f"  frame {k}: {v}")
