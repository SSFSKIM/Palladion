"""Where a remover's end restore lands in the release (c3/v1-remover-restore): every remover of the
SDK's Manim surface, in five places where its own end and its clean-up can differ, what each frame
draws. The release restores inside `clean_up_from_scene` (FadeOut's `interpolate(0)`,
ShowPassingFlash's whole paths, FadeTransform's `restore()`), which runs with the removal, at the
clean-up of the outermost group that holds the remover, else at the play's end.
Places, each a play then a 0.1 s play of another object (its first frame is what the clean-up left),
all on the frame grid at 30 fps:
  P1 a non-last member: Succession(Wait(0.1), X(0.2), Wait(0.1));
  P2 the last member of a Succession shorter than its play: Succession(X(0.2)) beside a 0.4 s Indicate;
  P3 a top-level remover shorter than its play: X(0.2) beside a 0.4 s Indicate;
  P4 a short member of a group: AnimationGroup(X(0.2), Wait(0.4));
  P5 a nested Succession: Succession(Wait(0.1), Succession(X(0.2), Wait(0.1)), Wait(0.1)).
Per frame, what is seen of X's mobject (None where nothing): the fill opacity for FadeOut, FadeTransform
(its source) and FocusOn (its dot); the x extent of the line's points for ShowPassingFlash, Uncreate,
Unwrite and Create(remover=True); for Flash, Broadcast and ShowPassingFlashWithThinningStrokeWidth,
whether any of its members' mobjects is seen.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I removers_restore.py"""
import tempfile
from manim import (Scene, VGroup, Line, Square, Circle, Triangle, Succession, AnimationGroup, Wait, Indicate, FadeOut,
                   ShowPassingFlash, FadeTransform, Uncreate, Unwrite, FocusOn, Broadcast, Flash, Create,
                   ShowPassingFlashWithThinningStrokeWidth, LEFT, RIGHT, UP, ORIGIN, RED, tempconfig)

FPS = 30
r9 = lambda v: round(float(v), 9)  # noqa: E731


def inked(m):
    if not len(m.points):
        return False
    xs, ys = m.points[:, 0], m.points[:, 1]
    size = max(xs.max() - xs.min(), ys.max() - ys.min())
    stroke = m.get_stroke_width() > 0 and m.get_stroke_opacity() > 1e-6 and size > 1e-6
    fill = m.get_fill_opacity() > 1e-6 and size > 1e-6
    return bool(stroke or fill)


def opacity(m, on):  # nothing is seen of a fill of no size (FocusOn's dot ends at radius 0)
    return r9(m.get_fill_opacity()) if on and inked(m) else None


def extent(m, on):
    if not on or not len(m.points):
        return None
    x0, x1 = r9(m.points[:, 0].min()), r9(m.points[:, 0].max())
    return (x0, x1) if x1 - x0 > 1e-6 and m.get_stroke_opacity() > 1e-6 else None


def seen(m, on):
    return True if on and any(inked(x) for x in m.family_members_with_points()) else None


CLASSES = {  # name: (make the animation of `run_time`, read(mobject, on the scene), the mobject read, on at start)
    "FadeOut": (lambda r: FadeOut(Square().set_fill(opacity=1).set_stroke(width=0), run_time=r), opacity, None, True),
    "ShowPassingFlash": (lambda r: ShowPassingFlash(Line(LEFT, RIGHT), run_time=r), extent, None, False),
    "FadeTransform": (lambda r: FadeTransform(Square().set_fill(opacity=1).set_stroke(width=0),
                                              Circle().set_fill(opacity=1).set_stroke(width=0).shift(2 * UP),
                                              run_time=r), opacity, "source", True),
    "Uncreate": (lambda r: Uncreate(Line(LEFT, RIGHT), run_time=r), extent, None, True),
    "Unwrite": (lambda r: Unwrite(Line(LEFT, RIGHT), run_time=r), extent, None, True),
    "Create(remover=True)": (lambda r: Create(Line(LEFT, RIGHT), run_time=r, remover=True), extent, None, False),
    "FocusOn": (lambda r: FocusOn(ORIGIN, color=RED, run_time=r), opacity, None, False),
    "Flash": (lambda r: Flash(ORIGIN, color=RED, run_time=r), seen, None, False),
    "Broadcast": (lambda r: Broadcast(Circle(color=RED), run_time=r), seen, None, False),
    "ShowPassingFlashWithThinningStrokeWidth": (
        lambda r: ShowPassingFlashWithThinningStrokeWidth(Line(LEFT, RIGHT), run_time=r), seen, None, False),
}
PLACES = {
    "P1 Succession(Wait(0.1), X(0.2), Wait(0.1))": lambda x, z: [Succession(Wait(0.1), x, Wait(0.1))],
    "P2 Succession(X(0.2)) beside a 0.4 s Indicate": lambda x, z: [Succession(x), Indicate(z, run_time=0.4)],
    "P3 X(0.2) beside a 0.4 s Indicate": lambda x, z: [x, Indicate(z, run_time=0.4)],
    "P4 AnimationGroup(X(0.2), Wait(0.4))": lambda x, z: [AnimationGroup(x, Wait(0.4))],
    "P5 Succession(Wait(0.1), Succession(X(0.2), Wait(0.1)), Wait(0.1))":
        lambda x, z: [Succession(Wait(0.1), Succession(x, Wait(0.1)), Wait(0.1))],
}

for name, (make, read, part, on0) in CLASSES.items():
    for place, anims in PLACES.items():
        rows = []

        class S(Scene):
            def construct(self):
                z = Triangle().shift(3 * RIGHT)
                x = make(0.2)
                # a group's mobject leaves out its introducing members' (Manim's AnimationGroup.group):
                # read every member's
                m = x.mobject[0] if part == "source" else \
                    VGroup(*[a.mobject for a in x.animations]) if hasattr(x, "animations") else x.mobject
                self.m = m
                self.add(z)
                if on0:
                    self.add(m)
                self.play(*anims(x, z))
                self.play(z.animate.shift(UP), run_time=0.1)
        with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
                "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
                "verbosity": "ERROR", "progress_bar": "none"}):
            sc = S(); r = sc.renderer; orig = r.add_frame

            def add_frame(frame, num_frames=1):
                on = any(x in sc.get_mobject_family_members() for x in sc.m.family_members_with_points()) \
                    if sc.m.family_members_with_points() else sc.m in sc.get_mobject_family_members()
                rows.append(read(sc.m, on)); return orig(frame, num_frames=num_frames)
            r.add_frame = add_frame
            sc.render()
        print(f"{name} [{place}]:")
        for k, v in enumerate(rows):
            print(f"  frame {k}: {v}")
