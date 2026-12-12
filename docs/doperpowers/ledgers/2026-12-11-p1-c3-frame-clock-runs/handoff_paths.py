"""The hand-offs group_winner.py and nonown_members.py's chained cases print, written with no
`.animate` builder (two builders on one object share its target in the release:
builders_order.py), each member a MoveAlongPath of one dot along a Line, rate smooth. Each
play is followed by a 0.1 s play of another object (its first frame is the play's end).
  winner: AnimationGroup(Wait(0.1), Wait(0.2), along (0, 0)->(1, 0) in 0.3 s, along
    (0, 0)->(0, 1) in 0.4 s, lag_ratio=1): per frame the group's time, the members begun and
    the centre (the fourth member begins at 0.6000000000000001 and its begin puts the dot at
    its path's start).
  zero-length: Succession(along (0, 0)->(1, 0) in 0.2, (1, 0)->(1, 1) in 0, (1, 1)->(2, 1) in 0.2).
  ease_in_sine: Succession(along (0, 0)->(1, 0) in 0.3, (1, 0)->(1, 1) in 0.4, rate_func=ease_in_sine).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I handoff_paths.py"""
import tempfile
from manim import (Scene, Dot, Line, Triangle, AnimationGroup, Succession, MoveAlongPath, Wait, UP, rate_functions,
                   tempconfig)

FPS = 30
r9 = lambda v: round(float(v), 9)
smooth, ease_in_sine = rate_functions.smooth, rate_functions.ease_in_sine
P3 = lambda x, y: [x, y, 0]
along = lambda d, a, b, r: MoveAlongPath(d, Line(P3(*a), P3(*b)), run_time=r, rate_func=smooth)


def run(make):
    rows = []

    class S(Scene):
        def construct(self):
            d, z = Dot(), Triangle()
            self.add(d, z)
            self.d, self.seen = d, None
            g = make(d)
            if isinstance(g, AnimationGroup) and not isinstance(g, Succession):
                print(f"  starts {[repr(float(x)) for x in g.anims_with_timings['start']]}")
                orig = g.interpolate

                def interpolate(alpha):
                    orig(alpha)
                    self.seen = (float(g.anim_group_time), [i for i, b in enumerate(g.anims_begun) if b])
                g.interpolate = interpolate
            self.play(g)
            self.play(z.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append((sc.seen, tuple(r9(v) for v in sc.d.get_center()[:2])))
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    return rows


CASES = {
    "winner": lambda d: AnimationGroup(Wait(0.1), Wait(0.2), along(d, (0, 0), (1, 0), 0.3),
                                       along(d, (0, 0), (0, 1), 0.4), lag_ratio=1),
    "zero-length": lambda d: Succession(along(d, (0, 0), (1, 0), 0.2), along(d, (1, 0), (1, 1), 0),
                                        along(d, (1, 1), (2, 1), 0.2)),
    "ease_in_sine": lambda d: Succession(along(d, (0, 0), (1, 0), 0.3), along(d, (1, 0), (1, 1), 0.4),
                                         rate_func=ease_in_sine),
}
for name, make in CASES.items():
    print(f"{name}:")
    for k, (seen, c) in enumerate(run(make)):
        print(f"  frame {k}: {'' if seen is None else f'group time {seen[0]!r}, members begun {seen[1]}, '}centre {c}")
