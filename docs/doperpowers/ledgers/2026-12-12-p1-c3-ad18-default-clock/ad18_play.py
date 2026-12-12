"""AD18: one owner play through the pinned Manim CE release's Cairo renderer, under the release's own meaning or a
hand-written per-property equivalent of that one play (V10, for the default-clock decision).

    <pinned venv>/bin/python -I -B ad18_play.py WORK MODULE SCENE PLAY LINE MODE OUT TAG

WORK is a working copy of the video's `source` (owner_set.shadow: scripts copied, data linked, Manim's Tex caches
copied); MODULE the scene file in it; PLAY the play index (0-based, every renderer play: `self.play` and
`self.wait` alike, as `renderer.num_plays` counts); LINE the source line that play must come from (the run stops
with an error if it does not); MODE `release` (the play as written) or `perprop` (only that play replaced by
`HANDS[SCENE]`); OUT a directory for TAG's PNGs and TAG-MODE.json.

The scene runs whole through `CairoRenderer.play`, its clock advancing a frame per frame as the release's does; the
raster is stubbed before PLAY (nothing before it is saved) and real from PLAY on, at 480 x 270 and 30 fps (the
owner's final renders were 30 fps). Saved: PLAY's first, middle (N // 2) and last (N - 1) frames, and the first frame
the next renderer play draws (its first animation frame, or a wait's frozen frame); the run then stops. Also the
state on return (drawn once `play` returns, before any later call), compared with the fourth. Each saved frame
carries the watched objects' rows in the writers golden's 15 columns (`read`, copied from
tests/parity/generators/writers.py)."""
import inspect, json, os, pathlib, socket, sys

WORK, MODULE, SCENE, PLAY, LINE, MODE, OUT, TAG = sys.argv[1:9]
PLAY, LINE = int(PLAY), int(LINE)
assert MODE in ("release", "perprop")


def _no_network(*a, **k):
    raise OSError("no network in this run")


socket.socket = type("socket", (), {"__init__": _no_network})
socket.create_connection = socket.getaddrinfo = socket.gethostbyname = _no_network

import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
from manim.animation.animation import Animation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402
from manim.utils.bezier import interpolate  # noqa: E402
from manim.utils import rate_functions as RF  # noqa: E402

VERSION = manim.__version__
COLUMNS = ["cx", "cy", "cz", "width", "height", "fill_r", "fill_g", "fill_b", "fill_a",
           "stroke_r", "stroke_g", "stroke_b", "stroke_a", "stroke_width", "in_family"]
OUTP = pathlib.Path(OUT)
OUTP.mkdir(parents=True, exist_ok=True)


def read(m, scene):
    """One row of `COLUMNS` for object `m` on `scene` now (writers.py's `read`)."""
    c = m.get_center()
    drawn = next((f for f in m.get_family() if f.has_points()), m)
    fill, stroke = drawn.get_fill_rgbas()[0], drawn.get_stroke_rgbas()[0]
    on = m in scene.get_mobject_family_members()
    return [float(c[0]), float(c[1]), float(c[2]), float(m.width), float(m.height), *map(float, fill),
            *map(float, stroke), float(drawn.get_stroke_width()), 1.0 if on else 0.0]


def members(m):
    """Per drawn member: centre, width, height, fill and stroke rgba (first), stroke width: for the SDK rebuild."""
    out = []
    for f in m.family_members_with_points():
        c = f.get_center()
        out.append({"centre": [float(x) for x in c], "width": float(f.width), "height": float(f.height),
                    "fill": [float(x) for x in f.get_fill_rgbas()[0]],
                    "stroke": [float(x) for x in f.get_stroke_rgbas()[0]],
                    "stroke_width": float(f.get_stroke_width()), "class": type(f).__name__})
    return out


# ---- hand-written per-property equivalents of the one play, built from the play's own arguments
class Hand(Animation):
    """The whole play as one animation (rate linear here: each property's own rate is applied inside)."""

    def __init__(self, anchor, prepare, apply, run_time):
        super().__init__(anchor, run_time=run_time, rate_func=RF.linear)
        self._prepare, self._apply = prepare, apply

    def begin(self):
        self._ctx = self._prepare()  # the pre-play state, before anything of the play is applied
        super().begin()

    def interpolate(self, alpha):
        self._apply(self._ctx, float(np.clip(alpha, 0.0, 1.0)))


RGBAS = ("fill_rgbas", "stroke_rgbas", "background_stroke_rgbas")


def hand_s06(args, kw):
    """`L.animate.shift(u), R.animate.shift(v), L.dots.animate.set_opacity(0), R.dots.animate.set_opacity(0)`:
    each molecule's points move by its shift at its builder's rate (the dots with them, being members); each dots
    group's fill, stroke and background-stroke alphas go to 0 at its builder's rate; nothing else is touched."""
    mols, dots = args[:2], args[2:]
    for b in mols:
        (mw,) = b.methods
        assert mw.method.__name__ == "shift" and len(mw.args) == 1 and not mw.kwargs, mw
    for b in dots:
        (mw,) = b.methods
        assert mw.method.__name__ == "set_opacity" and tuple(mw.args) == (0,) and not mw.kwargs, mw
    assert all(d.mobject in m.mobject.get_family() for m, d in zip(mols, dots))
    rate = lambda b: kw.get("rate_func", b.anim_args.get("rate_func", RF.smooth))  # noqa: E731

    def prepare():
        ctx = {"move": [], "fade": []}
        for b in mols:
            v = np.asarray(b.methods[0].args[0], dtype=float)
            ctx["move"].append((rate(b), [(m, m.points.copy(), v) for m in b.mobject.get_family() if m.has_points()]))
        for b in dots:
            target = b.mobject.copy().set_opacity(0)
            pairs = [(m, {a: getattr(m, a).copy() for a in RGBAS}, {a: getattr(t, a).copy() for a in RGBAS})
                     for m, t in zip(b.mobject.get_family(), target.get_family())]
            ctx["fade"].append((rate(b), pairs))
        return ctx

    def apply(ctx, a):
        for r, rows in ctx["move"]:
            s = r(a)
            for m, p0, v in rows:
                m.points = p0 + s * v
        for r, rows in ctx["fade"]:
            s = r(a)
            for m, c0, ct in rows:
                for at in RGBAS:
                    setattr(m, at, interpolate(c0[at], ct[at], s))
    return Hand(mols[0].mobject, prepare, apply, kw["run_time"])


def hand_s15(args, kw):
    """`FadeIn(h), Indicate(h, color=c, scale_factor=1.8)`: the fade's alphas (fill, stroke, background stroke) go
    from 0 to h's own at FadeIn's rate; Indicate's points (scaled 1.8 about h's centre) and colours (to c) go there
    and back at Indicate's rate; nothing else is touched."""
    fin, ind = args
    assert type(fin) is manim.FadeIn and type(ind) is manim.Indicate and fin.mobject is ind.mobject
    assert not np.any(fin.shift_vector) and fin.scale_factor == 1, "FadeIn with a shift or scale"
    h = fin.mobject

    def prepare():
        start = h.copy()
        target = h.copy()
        target.scale(ind.scale_factor)
        target.set_color(ind.color)
        return [(m, m0, mt) for m, m0, mt in zip(h.get_family(), start.get_family(), target.get_family())]

    def apply(rows, a):
        f, i = fin.rate_func(a), ind.rate_func(a)
        for m, m0, mt in rows:
            if m.has_points():
                m.points = interpolate(m0.points, mt.points, i)
            for at in RGBAS:
                c = interpolate(getattr(m0, at), getattr(mt, at), i)
                c[:, 3] = getattr(m0, at)[:, 3] * f
                setattr(m, at, c)
    return Hand(h, prepare, apply, kw["run_time"])


def watch_s06(args):
    return {"L.dots": args[2].mobject, "R.dots": args[3].mobject}


def watch_s15(args):
    return {"holes": args[0].mobject}


HANDS = {"S06_ResonanceHybrid": (hand_s06, watch_s06), "S15_P3_Solve": (hand_s15, watch_s15)}

# ---- the renderer, hooked
S = {"raster": False, "plays": [], "watch": {}, "frames": [], "k": 0, "n": None, "scene": None, "done": False,
     "return_img": None, "spec": None}
PNG = {0: "1-first", "mid": "2-middle", "last": "3-last", "after": "4-after"}


class Done(BaseException):
    pass


def site():
    want = os.path.realpath(os.path.join(WORK, MODULE))
    for fr in inspect.stack(context=0):
        if os.path.realpath(fr.filename) == want and fr.function == "construct":
            return fr.lineno
    return None


def kinds(args):
    out = []
    for a in args:
        if isinstance(a, manim.mobject.mobject._AnimationBuilder):
            out.append(f"{type(a.mobject).__name__}.animate." + ".".join(m.method.__name__ for m in a.methods))
        else:
            out.append(type(a).__name__)
    return out


def snap(renderer, scene, label, t):
    img = np.array(renderer.camera.pixel_array)
    Image.fromarray(img[:, :, :3]).save(OUTP / f"{TAG}_{MODE}_{label}.png")
    S["frames"].append({"label": label, "frame": S["k"], "time": t,
                        "rows": {n: read(m, scene) for n, m in S["watch"].items()}})
    return img


_play, _render, _update_frame, _static, _freeze = (CairoRenderer.play, CairoRenderer.render,
                                                   CairoRenderer.update_frame, CairoRenderer.save_static_frame_data,
                                                   CairoRenderer.freeze_current_frame)


def play(self, scene, *args, **kw):
    i = self.num_plays
    S["scene"] = scene
    S["plays"].append({"play": i, "line": site(), "what": kinds(args), "kw": {k: repr(v) for k, v in kw.items()},
                       "t0": self.time})
    if i == PLAY:
        if S["plays"][-1]["line"] != LINE:
            raise SystemExit(f"play {PLAY} comes from line {S['plays'][-1]['line']}, not {LINE}: stopping")
        hand, watch = HANDS[SCENE]
        S["watch"] = watch(args)
        S["spec"] = {n: members(m) for n, m in S["watch"].items()}
        S["spec_kinds"] = kinds(args)
        if SCENE == "S06_ResonanceHybrid":
            S["spec"]["shift"] = {n: [float(x) for x in args[j].methods[0].args[0]] for n, j in (("L", 0), ("R", 1))}
        else:
            S["spec"]["indicate"] = {"color": [float(x) for x in manim.ManimColor(args[1].color).to_rgba()],
                                     "scale_factor": float(args[1].scale_factor),
                                     "rates": [args[0].rate_func.__name__, args[1].rate_func.__name__]}
        S["raster"] = True
        S["k"] = 0
        if MODE == "perprop":
            args = (hand(args, kw),)
    if i == PLAY + 1:
        S["next"] = True
    _play(self, scene, *args, **kw)
    if i == PLAY:
        S["k"] = None
        self.static_image = None
        _update_frame(self, scene, ignore_skipping=True)
        S["return_img"] = np.array(self.camera.pixel_array)
        S["return_rows"] = {n: read(m, scene) for n, m in S["watch"].items()}
        S["return_t"] = self.time


def render(self, scene, time, moving_mobjects=None):
    _render(self, scene, time, moving_mobjects)
    if S.get("next"):
        after(self, scene, "next play's first frame")
    if S["k"] is not None and S["raster"] and S["plays"][-1]["play"] == PLAY:
        if S["n"] is None:
            S["n"] = len(np.arange(0, scene.duration, 1 / self.camera.frame_rate))
            S["frames_t"] = scene.duration
        n = S["n"]
        for key, k in ((0, 0), ("mid", n // 2), ("last", n - 1)):
            if S["k"] == k:
                snap(self, scene, PNG[key], time)
        S["k"] += 1


def after(self, scene, how):
    S["k"] = "after"
    img = snap(self, scene, PNG["after"], self.time)
    S["after_how"] = how
    S["after_vs_return_maxdiff"] = int(np.abs(img.astype(int) - S["return_img"].astype(int)).max())
    raise Done()


def freeze(self, duration):
    if S.get("next"):
        after(self, S["scene"], "next play's frozen (wait) frame")
    _freeze(self, duration)


def update_frame(self, *a, **k):
    if S["raster"]:
        _update_frame(self, *a, **k)


def static(self, scene, static_mobjects):
    if S["raster"]:
        return _static(self, scene, static_mobjects)
    self.static_image = None


CairoRenderer.play, CairoRenderer.render, CairoRenderer.freeze_current_frame = play, render, freeze
CairoRenderer.update_frame, CairoRenderer.save_static_frame_data = update_frame, static
manim.Scene.add_sound = lambda self, *a, **k: None

import importlib.util  # noqa: E402

config.dry_run, config.disable_caching, config.media_dir = True, True, str(pathlib.Path(WORK).parent / "media")
config.verbosity, config.progress_bar = "ERROR", "none"
config.pixel_width, config.pixel_height, config.frame_rate = 480, 270, 30
os.chdir(WORK)
module_path = pathlib.Path(WORK, MODULE)
sys.path[:0] = [str(module_path.parent), WORK]
np.random.seed(0)
spec = importlib.util.spec_from_file_location(module_path.stem, module_path)
module = importlib.util.module_from_spec(spec)
sys.modules[module_path.stem] = module
spec.loader.exec_module(module)
cls = getattr(module, SCENE)
how = "stopped after the next play's first frame"
try:
    cls().render()
    how = "the scene ended before another play"
except Done:
    pass
if S["k"] != "after":  # no later play: the state on return is the frame Manim would draw next
    Image.fromarray(S["return_img"][:, :, :3]).save(OUTP / f"{TAG}_{MODE}_{PNG['after']}.png")
    S["frames"].append({"label": PNG["after"], "frame": "return", "time": S["return_t"], "rows": S["return_rows"]})
    S["after_how"] = "state on return (no later play)"
json.dump({"manim": VERSION, "scene": SCENE, "module": MODULE, "play": PLAY, "line": LINE, "mode": MODE,
           "fps": 30, "frames": S["n"], "run_time": S.get("frames_t"), "columns": COLUMNS, "plays": S["plays"],
           "target_what": S.get("spec_kinds"), "spec": S["spec"], "saved": S["frames"],
           "return": {"time": S.get("return_t"), "rows": S.get("return_rows")}, "after_how": S.get("after_how"),
           "after_vs_return_max_pixel_diff": S.get("after_vs_return_maxdiff"), "end": how},
          open(OUTP / f"{TAG}-{MODE}.json", "w"), indent=1)
print(f"manim {VERSION} {SCENE} play {PLAY} {MODE}: N={S['n']}, saved {[f['label'] for f in S['frames']]}, {how}")
