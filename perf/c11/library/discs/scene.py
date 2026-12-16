r"""The owner's `S02_SliceIt` (calcab-u8c05-disc-method, `scenes.py` with `style.py`), translated
into Palladion's SDK as a discovery sweep of its 3D: a ThreeDScene at a three-quarter camera with
3-D axes, a yellow spindle, the curve y = sqrt(x) and the translucent solid it sweeps; nine cut
rings drawn round the solid; three step captions and three icons fixed in the frame; the solid
fading, one teal coin (a cylinder) fading in, a red oblique cutting plane fading in, turning and
fading out; the coin sliding along the axis; the camera swinging round to look down the axis.

    python3 scene.py --encode --preset master-1080p --out <dir>

Where the SDK's 3D stops, in the owner's order (each is a NameError, AttributeError or a refusal;
the workaround follows the arrow):

- `ThreeDScene` is not exported (NameError), nor `set_camera_orientation` / `move_camera` on the
  SDK's Scene (AttributeError; no MANIM_IDIOM, no form named). -> The camera is the core
  `palladion.core.Camera` node (`ManimCamera3D`): perspective, vertical field of view
  2*atan(4/20), placed at focal distance 20 from the frame centre along (phi, theta) and turned
  by Manim's rotation, so it projects exactly as Manim's ThreeDCamera (no exponential
  projection). phi and theta are ValueTrackers, so `move_camera` is a play of their `.animate`.
  Lights: the core `Light` nodes (an environment and a sun from Manim's light source
  direction, -7, -9, 10); Manim's Cairo shading (0.5 (n.l)^3 added to the sRGB colour) has no
  counterpart: the lit variant used Tier 1; this shot is unlit.
- `ThreeDAxes` is not exported (NameError; the coverage table lists it as `same`, pending V7).
  `Line3D` is not exported (NameError). -> Both are tubes (`ParametricSurface`), the axes
  at Manim's stroke width (0.02 units) and 0.5 opacity, depth-tested as Manim depth-sorts
  ThreeDAxes' pieces (they are shade_in_3d). The axes' geometry (its origin at data 2.25 on x,
  its ticks) is Manim's own, read from `geometry.json.gz`.
- `ParametricFunction` with a z raises `_ZRefused` ("a 3D curve (z set) needs Curve3D, which is
  not evaluated yet"); an `InWorld` card holding a stroke builds and then fails the render
  (TIER1_CARD_UNSUPPORTED "a stroke (a card draws fills)", probe/probe_inworld.py). -> The curve
  and the nine cut rings are drawn as Manim's Cairo camera draws a path that is not shaded in 3D:
  its Bezier control points projected by the camera (Manim's own `project_points`, in
  `geometry.json.gz`), drawn over the 3D. They are on screen only while the camera is still.
- `Surface` is not exported (NameError); `ParametricSurface` takes no `fill_opacity`,
  `checkerboard_colors`, `stroke_*` (TypeError), and its `resolution` counts samples where
  Manim's counts faces (`resolution=(1, n)` built in Python and was refused by the build:
  PACKAGE_INVALID "a parametric surface has at least 2 samples along u and along v (Rebuild the
  package from its script with this engine build's SDK.)"). -> `ParametricSurface` in the first
  checker colour, `set_opacity` for the fill opacity, double-sided (`node.double_sided`), Manim's
  faces + 1 samples; no checkerboard (the solid's dark squares are missing); the solid's mesh
  lines are left out, the oblique plane's 7 x 7 (which carry it edge-on) are thin tubes.
- Lit (the SDK's default for a surface) Manim's colours came out washed out under any lights I
  set; the delivered render is display-referred (core `node.domain`, unlit), which keeps the
  authored colour (`LIT`). Tier 1 composites translucent surfaces in linear light where Manim
  blends sRGB-encoded values, so the translucent solid and plane are brighter than the owner's.
- `Cylinder` is not exported (NameError). -> Manim's cylinder rebuilt: a tube and its two end
  discs (`show_ends`), as `ParametricSurface`s in a Group, at Manim's resolution.
- `add_fixed_in_frame_mobjects` / `add_fixed_orientation_mobjects` (AttributeError). -> Any 2D
  content outside an `InWorld` is screen content, so fixed in frame is the default; the two
  fixed-orientation axis names sit at their projected centres (Manim moves such a mobject by its
  centre's projection and nothing else), which stay put until they fade, before the swing.

- `Tex(r"1.\ \ cut into thin slabs")` draws "1.thick thick cut into thin slabs" (no diagnostic;
  `~` draws a tilde): written `1.$\ \ $cut`, which measures as TeX's two spaces.

Otherwise translated line by line on Manim's frame clock, as `../formula/scene.py`: `Beat` keeps
the release's `renderer.time` for the cue arithmetic; no play-level `run_time` (`rt`);
`guard_fades` / `assert_scene_clear` are checks that draw nothing (no-ops).
"""

from __future__ import annotations

import gzip
import json
from pathlib import Path

import numpy as np

import palladion
from palladion import *  # noqa: F403
from palladion.core import Camera, Light, Node

FPS = 30
DT = 1 / FPS
HERE = Path(__file__).resolve().parent
GEO = json.loads(gzip.decompress((HERE / "geometry.json.gz").read_bytes()))

# ---------------------------------------------------------------- style.py
CURVE_C = BLUE_B
REGION_C = BLUE_D
AXIS_C = YELLOW
RADIUS_C = ORANGE
DISC_C = TEAL
RESULT_C = GREEN_B
ERROR_C = RED
GHOST_C = GREY_B

A, B = 0.0, 4.0


def F(x):
    return np.sqrt(x)


X3 = [-0.5, 5.0, 1]
R3 = [-2.4, 2.4, 1]
UNIT3 = 1.0

FACE_ON = dict(phi=88 * DEGREES, theta=-90 * DEGREES)
THREE_Q = dict(phi=68 * DEGREES, theta=-56 * DEGREES)
MID_SWING = dict(phi=90 * DEGREES, theta=-16 * DEGREES)
DOWN_AXIS = dict(phi=90 * DEGREES, theta=0 * DEGREES)

# The surfaces' radiometric domain. The SDK's ParametricSurface is lit (scene-referred, through the
# view transform); lit by the core lights below (an environment of 1.0 and a sun of 1.5 from
# Manim's light direction) Manim's colours came out washed out (BLUE_D side (11, 56, 77) in the
# owner's render, (92, 139, 151) lit; TEAL coin (88, 197, 169) and (140, 175, 169): s02_lit.py,
# disc_S02_lit.mp4). Display-referred (core `node.domain`) keeps the authored colour, unlit.
LIT = False

FOCAL = 20.0  # Manim's ThreeDCamera focal_distance
O3 = np.array(GEO["origin"])  # ThreeDAxes' c2p(0, 0, 0): Manim centres the axes on their ranges' middles


class Stage3D:
    """`stage3d()`: ThreeDAxes' coordinates (`c2p`) and its drawing, as tubes."""

    def __init__(self):
        self.drawn = Group(*[tube(np.array(p["points"][0]), np.array(p["points"][-1]), 0.01, GREY,
                                  opacity=0.5, around=6)
                             for p in GEO["axes"] if p["stroke_width"] > 0])

    @staticmethod
    def c2p(x, y, z):
        return O3 + np.array([x, y, z], dtype=float) * UNIT3


def surface(fn, u_range, v_range, resolution, colour, opacity, key=None):
    """Manim's `Surface(..., resolution=(nu, nv), fill_opacity=o, checkerboard_colors=[c, ...])`, as the
    SDK has it. Manim's resolution counts faces; the SDK's counts samples (a build refused
    `resolution=(1, n)`: "a parametric surface has at least 2 samples along u and along v"), so
    Manim's (nu, nv) faces are (nu + 1, nv + 1) samples here."""
    s = ParametricSurface(fn, u_range=u_range, v_range=v_range, resolution=(resolution[0] + 1, resolution[1] + 1),
                          color=colour, key=key)
    s.node.double_sided = True
    if not LIT:
        s.node.domain = Node.DOMAINS["display"]  # authored colour kept, unlit (see LIT)
    s.set_opacity(opacity)
    return s


def tube(start, end, radius, colour, opacity=1.0, around=12):
    """Manim's `Line3D` (a Cylinder of radius `thickness` from start to end)."""
    start, end = np.asarray(start, float), np.asarray(end, float)
    axis = end - start
    n = axis / np.linalg.norm(axis)
    a = np.cross(n, [0.0, 0.0, 1.0]) if abs(n[2]) < 0.9 else np.cross(n, [1.0, 0.0, 0.0])
    a /= np.linalg.norm(a)
    b = np.cross(n, a)

    def fn(u, v):
        p = [start[i] + axis[i] * u + radius * (a[i] * np.cos(v) + b[i] * np.sin(v)) for i in range(3)]
        return (p[0], p[1], p[2])

    t = surface(fn, (0.0, 1.0), (0.0, TAU), (1, around), colour, opacity)
    t.node.double_sided = False  # a stroke's one layer, not a front and a back
    return t


def spindle(ax):
    return tube(ax.c2p(X3[0], 0, 0), ax.c2p(X3[1], 0, 0), 0.018, AXIS_C)


def projected_path(p, **style):
    """A path Manim's ThreeDCamera draws flat: its projected Bezier control points."""
    pts = np.array(p["proj"], dtype=float)
    pts[:, 2] = 0.0
    m = VMobject(**style)
    m.set_anchors_and_handles(pts[0::4], pts[1::4], pts[2::4], pts[3::4])
    return m


def curve3d(ax):
    return projected_path(GEO["curve"][0], color=CURVE_C, stroke_width=7)


def solid_surface(ax, resolution=(18, 26)):
    # parametrised by RADIUS u (x = u^2) -- see region_sheet for why.
    def fn(u, v):
        o = ax.c2p(0, 0, 0)
        return (o[0] + u * u, o[1] + u * np.sin(v), o[2] + u * np.cos(v))
    return surface(fn, (0.0, float(F(B))), (0.0, TAU), resolution, REGION_C, 0.62, key="solid")


def coin(ax, x_centre, dx, colour=DISC_C, opacity=0.75):
    """One slice of the solid, as a real cylinder standing across the spindle: Manim's
    `Cylinder(radius, height, direction=RIGHT, resolution=(2, 20))` with its two ends."""
    o = ax.c2p(x_centre, 0, 0)
    r = float(np.linalg.norm(ax.c2p(x_centre, 0, F(x_centre)) - o))
    h = float(np.linalg.norm(ax.c2p(x_centre + dx, 0, 0) - o))

    def side(u, v):  # Manim's (r cos v, r sin v, u) turned so its z is RIGHT: (u, r sin v, -r cos v)
        return (o[0] + u, o[1] + r * np.sin(v), o[2] - r * np.cos(v))

    def end(x):
        def fn(s, v):
            return (o[0] + x + 0.0 * s, o[1] + s * r * np.sin(v), o[2] - s * r * np.cos(v))
        return fn

    return Group(surface(side, (-h / 2, h / 2), (0.0, TAU), (2, 20), colour, opacity),
                 surface(end(-h / 2), (0.0, 1.0), (0.0, TAU), (1, 64), colour, opacity),
                 surface(end(h / 2), (0.0, 1.0), (0.0, TAU), (1, 64), colour, opacity))  # the ends are Circles


class ManimCamera3D:
    """Manim's ThreeDCamera as the core camera node: phi and theta are trackers."""

    def __init__(self, phi, theta, gamma=0.0):
        assert gamma == 0.0
        self.phi, self.theta = ValueTracker(phi), ValueTracker(theta)
        p, t = self.phi.get_value(), self.theta.get_value()
        cam = Camera(key="camera3d")
        cam.vertical_fov = 2 * np.arctan(4.0 / FOCAL)  # the frame's 8 units high at the focal plane
        # Manim projects R (x - centre) with R = Rz(gamma) Rx(-phi) Rz(-theta - 90 deg), d / (d - z):
        # the eye is at R^T (0, 0, d), its axes R^T e_x, R^T e_y, R^T e_z: the quaternion of
        # Rz(theta + 90 deg) Rx(phi).
        cam.translation = (FOCAL * np.sin(p) * np.cos(t), FOCAL * np.sin(p) * np.sin(t), FOCAL * np.cos(p))
        a, b = (t + PI / 2) / 2, p / 2
        cam.rotation = (np.cos(a) * np.sin(b), np.sin(a) * np.sin(b), np.sin(a) * np.cos(b), np.cos(a) * np.cos(b))
        self.node = cam


def lights():
    """Manim's light source (9 DOWN + 7 LEFT + 10 OUT) as a sun, and an environment."""
    b = np.array([-7.0, -9.0, 10.0])
    b /= np.linalg.norm(b)
    up = np.array([0.0, 0.0, 1.0])
    r = np.cross(up, b)
    r /= np.linalg.norm(r)
    m = np.column_stack([r, np.cross(b, r), b])
    w = np.sqrt(max(0.0, 1.0 + np.trace(m))) / 2
    q = ((m[2, 1] - m[1, 2]) / (4 * w), (m[0, 2] - m[2, 0]) / (4 * w), (m[1, 0] - m[0, 1]) / (4 * w), w)
    sun = Light(kind="directional", key="sun")
    sun.rotation = tuple(float(c) for c in q)
    sun.illuminance = 1.5
    sky = Light(kind="environment", key="sky")
    sky.illuminance = 1.0
    return sun, sky


# ---------------------------------------------------------------- style.py: cues, on the release's clock
# style.py's cues_for("S02_SliceIt"), BEATS and MEASURED, computed by its own code.
CUES = [0.3, 2.6896774193548385, 15.320829493087558, 22.14847926267281, 28.634746543778803, 31.02442396313364,
        37.85207373271889, 45.02110599078341, 54.57981566820276, 59.01778801843318, 68.23511520737327]
TARGET = 76.0
AUDIO_END = 0.3 + 74.08


class Beat:
    """BeatMixin on the release's clock: `time` is the release's `renderer.time`."""
    # Each play goes onto the root as it is made (not collected and wrapped at the end), so a base
    # edit written between plays raises BASE_EDIT_AFTER_TIMELINE instead of applying from frame 0.

    def __init__(self):
        self.scene = Scene(fps=FPS, frame_clock="manim")
        self.items, self.time, self.started = [], 0.0, False
        self.root = Sequential()
        self.scene.timeline = self.root
        self.c, self.target, self.audio_end = CUES, TARGET, AUDIO_END
        self.frames = 0

    def add(self, *mobjects):
        if self.started:
            self.root.add(Add(*mobjects))
        else:
            self.scene.add(*mobjects)

    def play(self, *animations):
        r = max(float(a.run_time) for a in animations)
        frames = len(np.arange(0, r, DT))
        self.root.add(animations[0] if len(animations) == 1 else Parallel(*animations))
        self.started = True
        self.frames += frames
        for _ in range(frames):
            self.time += DT

    def wait(self, seconds):
        frames = int(seconds / DT)
        if frames:
            self.root.add(Wait(seconds))
            self.started = True
        self.frames += frames
        self.time += frames * DT

    def cue(self, k):
        t = self.c[k] if isinstance(k, int) else float(k)
        if t > self.time:
            self.wait(t - self.time)

    def span(self, k, n=1):
        start = self.c[k]
        end = self.c[k + n] if k + n < len(self.c) else self.audio_end
        return max(0.4, end - start)

    def hold(self):
        if self.target > self.time + 1e-3:
            self.wait(self.target - self.time)

    # ThreeDScene, as the core camera node
    def set_camera_orientation(self, phi, theta):
        self.camera3d = ManimCamera3D(phi, theta)
        self.add(Mobject(self.camera3d.node), *[Mobject(n) for n in lights()])

    def move_camera(self, phi=None, theta=None, run_time=1.0):
        anims = []
        if phi is not None:
            anims.append(self.camera3d.phi.animate(**rt(run_time)).set_value(phi))
        if theta is not None:
            anims.append(self.camera3d.theta.animate(**rt(run_time)).set_value(theta))
        self.play(*anims)


def rt(r, rate_func=None):
    kw = {"run_time": r}
    if rate_func is not None:
        kw["rate_func"] = rate_func
    return kw


# ---------------------------------------------------------------- S02_SliceIt.construct
def construct(self: Beat):
    self.set_camera_orientation(**THREE_Q)
    ax = Stage3D()
    rod = spindle(ax)
    curve = curve3d(ax)
    solid = solid_surface(ax)
    # add_fixed_orientation_mobjects: each name moved by its centre's projection (THREE_Q, still until they fade)
    names = VGroup(MathTex("x", font_size=34).move_to(np.array(GEO["names_proj"]["x"]) * [1, 1, 0]),
                   MathTex("y", font_size=34).move_to(np.array(GEO["names_proj"]["y"]) * [1, 1, 0]))
    self.add(ax.drawn, rod, curve, solid)                     # carried in silently
    self.add(names)

    steps = VGroup(
        Tex(r"1.$\ \ $cut into thin slabs", font_size=28),
        Tex(r"2.$\ \ $area of one face $\times$ thickness", font_size=28),
        Tex(r"3.$\ \ $add them up: $\displaystyle\int$", font_size=28),
    ).arrange(DOWN, buff=0.36, aligned_edge=LEFT).to_corner(UL, buff=0.55)

    icons = VGroup(
        Square(side_length=0.5, color=GHOST_C),
        Triangle(color=GHOST_C).scale(0.34),
        Arc(radius=0.3, start_angle=0, angle=PI, color=GHOST_C),
    ).arrange(RIGHT, buff=0.5).next_to(steps, DOWN, buff=0.55, aligned_edge=LEFT)

    cuts = VGroup(*[projected_path(c[0], color=GREY, stroke_width=2.5) for c in GEO["cuts"]])

    slab = coin(ax, 2.0, 0.42)
    oblique_fn = lambda u, v: tuple(ax.c2p(0, 0, 0) + np.array([2.0 + 0.5 * u, v, u * 1.15], dtype=object))
    oblique = surface(oblique_fn, (-2.0, 2.0), (-2.0, 2.0), (6, 6), ERROR_C, 0.28, key="oblique")
    # Manim's Surface strokes each face (stroke_width=1, stroke_opacity=0.5): its 7 x 7 mesh lines,
    # which ParametricSurface does not draw, as tubes on the plane.
    P = lambda u, v: np.array([float(c) for c in oblique_fn(u, v)])
    grid = [tube(P(k, -2.0), P(k, 2.0), 0.005, ERROR_C, 0.5, around=4) for k in np.linspace(-2, 2, 7)] + \
           [tube(P(-2.0, k), P(2.0, k), 0.005, ERROR_C, 0.5, around=4) for k in np.linspace(-2, 2, 7)]
    oblique = Group(oblique, *grid)

    # [0] "Last chapter we built volumes by slicing."
    self.cue(0)
    self.play(Write(steps[0], **rt(1.6)))
    # [1] "Take a solid, cut it into thin slabs ... add up the slabs."
    self.cue(1)
    self.play(LaggedStart(*[Create(c) for c in cuts], lag_ratio=0.4, **rt(5.0)))
    self.cue(self.c[1] + 6.0)
    self.play(Write(steps[1], **rt(2.0)))
    self.cue(self.c[1] + 9.6)
    self.play(Write(steps[2], **rt(2.0)))
    # [2] "That whole strategy carries over ... one change in what we choose."
    self.cue(2)
    self.play(Indicate(steps, color=WHITE, scale_factor=1.04, **rt(1.6)))
    # [3] "squares, triangles, semicircles, standing on a base region"
    self.cue(3)
    self.play(LaggedStart(*[GrowFromCenter(i) for i in icons], lag_ratio=0.35, **rt(3.0)))
    # [4] "This time we pick nothing at all."
    self.cue(4)
    self.play(FadeOut(*icons, shift=DOWN * 0.4, **rt(1.6)))
    # [5] "But we do still have to choose where to cut..."
    self.cue(5)
    self.play(cuts.animate(**rt(1.8)).set_stroke(color=WHITE, opacity=0.95))
    # [6] "Cut perpendicular to the axis we spun around..."
    self.cue(6)
    self.play(solid.animate(**rt(1.6)).set_opacity(0.22), FadeOut(cuts, **rt(1.6)))
    self.play(FadeIn(slab, scale=0.85, **rt(1.6)))
    # [7] "Cut in any other direction ... awkward shapes that keep changing."
    self.cue(7)
    self.play(FadeIn(oblique, **rt(1.5)))
    self.play(Rotate(oblique, 0.55, axis=OUT, about_point=ax.c2p(2, 0, 0), **rt(3.2)))
    self.play(FadeOut(oblique, **rt(1.5)))
    # [8] "So -- watch what a single slab of this solid actually looks like."
    self.cue(8)
    self.play(FadeOut(*steps, **rt(1.2)))
    self.play(Indicate(slab, color=DISC_C, scale_factor=1.06, **rt(1.6)))
    # [9] "...slide that slab out to the side."
    self.cue(9)
    shift_x = ax.c2p(4.4, 0, 0) - ax.c2p(2.0, 0, 0)
    self.play(slab.animate(**rt(min(6.5, self.span(9)))).shift(shift_x))
    # [10] "The face we're looking at was made by a spin..."
    self.cue(10)
    self.play(FadeOut(names, **rt(1.0)), FadeOut(curve, **rt(1.0)))
    self.move_camera(**MID_SWING, run_time=min(6.0, self.span(10)))

    self.hold()


def build() -> Scene:
    beat = Beat()
    construct(beat)
    print(f"S02_SliceIt: {beat.frames} frames on the release's clock (owner's render: 2280)")
    return beat.scene


if __name__ == "__main__":
    palladion.run(build())
