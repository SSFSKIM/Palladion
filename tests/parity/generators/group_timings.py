"""Golden: group timings as the pinned release plays them (C3 V10, for the frame-clock plan's part 1, whose helper
for a group's run time and hand-offs must equal Manim's float64 arithmetic). Runs under the pinned release's venv,
never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/group_timings.py

Each case is one play of a `LaggedStart`, `AnimationGroup` or `Succession` (sometimes nested one level, sometimes
beside a longer animation in the same play), played through a real `Scene` at 15, 30 and 60 fps in the release's
full loop with the raster stubbed. Nothing is computed from `anims_with_timings`: the frames are read from the
release as it plays, by wrapping `begin`, `interpolate` and `finish` on `Animation`, `AnimationGroup` and
`Succession` and counting `Scene.update_to_time` calls. Frame -1 is before the loop (`begin_animations`), frames
0 .. frames-1 are the loop's, and `frames` is the clean-up after it (`finish`).

Per case: `run_time`, the group's run time as the release built it (its float sums). Per case and fps: `frames`,
the play's frame count; and per member, keyed by its index path ("2", or "1.0" inside a nested group, groups
included), a list in the order of the golden's `member_fields`: `begin` and `finish`, the frames of those calls
(null if never called); `first`, the first frame >= 0 at which it is interpolated; `moving`, the first frame >= 0 at
which its alpha is above 0; `done`, the first frame at which its alpha is at least 1; `last`, the last frame at
which it is interpolated. A
`Succession` hands off to member i at its `begin` and from it at its `finish`; an `AnimationGroup` or `LaggedStart`
member is begun with the group and is updated from `first` to `last`, reaching its end at `done`.

Cases (seeded): the named ones first (C3's two Succession checks, the part 1 review's three, and a Succession whose
rate function never reaches its last member's end beside a longer play), then random ones. Member run times are
drawn from what authors write, parsed as literals: multiples of 0.05 and 0.1 (`0.3`, not `3 * 0.1`), `k / 30`,
`k / 15`, `k / 60`, thirds, whole seconds, a few zeros, and arbitrary floats. Grid values make the float sums land
on or next to frame boundaries, where a rational port and the release part. Lag ratios 0, 0.05, 0.1, 0.2, 0.25,
0.3, 0.5, 1 and arbitrary ones; a group `run_time` from the same pools or none; group rate functions linear,
smooth, rush_into, rush_from, double_smooth and ease_in_out_sine.
"""

from __future__ import annotations

import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from manim import config  # noqa: E402
from manim.animation.animation import Animation  # noqa: E402
from manim.animation.composition import AnimationGroup, LaggedStart, Succession  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402
from manim.utils import rate_functions as RF  # noqa: E402

from _golden import write  # noqa: E402

FPS = (15, 30, 60)
RATES = {"linear": RF.linear, "smooth": RF.smooth, "rush_into": RF.rush_into, "rush_from": RF.rush_from,
         "double_smooth": RF.double_smooth, "ease_in_out_sine": RF.ease_in_out_sine}
KINDS = {"LaggedStart": LaggedStart, "AnimationGroup": AnimationGroup, "Succession": Succession}


def short_rate(t: float) -> float:
    """Never reaches 1: a Succession under it never reaches its last member's end."""
    return 0.8 * t


RATES["short (0.8 t)"] = short_rate

# ---- the release's loop, read as it plays
CairoRenderer.render = lambda self, scene, time, moving_mobjects=None: None
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
manim.Scene.add_sound = lambda self, *a, **k: None
STATE = {"frame": -1, "watch": {}, "log": {}}
_utt = manim.Scene.update_to_time


def update_to_time(self, t):
    STATE["frame"] += 1
    return _utt(self, t)


manim.Scene.update_to_time = update_to_time
_tp = manim.Scene._get_animation_time_progression


class _Progression:
    """The loop's time progression; once it is exhausted the frame count moves past the loop, so the clean-up's
    `finish` calls are read at frame `frames`."""

    def __init__(self, inner):
        self.inner = inner

    def __iter__(self):
        yield from self.inner
        STATE["frame"] += 1

    def __getattr__(self, name):
        return getattr(self.inner, name)


def time_progression(self, *a, **k):
    return _Progression(_tp(self, *a, **k))


manim.Scene._get_animation_time_progression = time_progression


def watch(cls, name):
    orig = getattr(cls, name)

    def wrapped(self, *a, **k):
        path = STATE["watch"].get(id(self))
        if path is not None:
            e = STATE["log"].setdefault(path, {"begin": None, "finish": None, "first": None, "moving": None,
                                               "done": None, "last": None})
            f = STATE["frame"]
            if name == "begin" and e["begin"] is None:
                e["begin"] = f
            elif name == "finish" and e["finish"] is None:
                e["finish"] = f
            elif name == "interpolate":
                alpha = a[0] if a else k["alpha"]
                if f >= 0:
                    e["first"] = f if e["first"] is None else e["first"]
                    e["last"] = f
                if f >= 0 and alpha > 0 and e["moving"] is None:
                    e["moving"] = f
                if alpha >= 1 and e["done"] is None:
                    e["done"] = f
        return orig(self, *a, **k)
    setattr(cls, name, wrapped)


for _c in (Animation, AnimationGroup, Succession):
    for _n in ("begin", "interpolate", "finish"):
        if _n in vars(_c):
            watch(_c, _n)


def build(spec, path=""):
    """An animation from a spec: a member is a run time or a group dict; its index path is registered."""
    if isinstance(spec, dict):
        members = [build(m, f"{path}.{i}" if path else str(i)) for i, m in enumerate(spec["members"])]
        kw = {"rate_func": RATES[spec["rate"]]}
        if spec.get("lag") is not None:
            kw["lag_ratio"] = spec["lag"]
        if spec.get("run_time") is not None:
            kw["run_time"] = spec["run_time"]
        a = KINDS[spec["kind"]](*members, **kw)
    elif spec == "FadeIn":
        a = manim.FadeIn(manim.Dot())
    else:
        a = Animation(manim.Mobject(), run_time=spec, rate_func=RF.linear)
    if path:
        STATE["watch"][id(a)] = path
    return a


class Case(manim.Scene):
    SPEC = None

    def construct(self):
        group = build(self.SPEC["group"])
        STATE["run_time"] = float(group.run_time)
        extra = [Animation(manim.Mobject(), run_time=self.SPEC["beside"])] if self.SPEC.get("beside") else []
        self.play(group, *extra)


def play(spec, fps):
    config.frame_rate = fps
    STATE.update(frame=-1, watch={}, log={})
    Case.SPEC = spec
    Case().render()
    return {"frames": STATE["frame"],
            "members": {p: [e[f] for f in FIELDS] for p, e in sorted(STATE["log"].items())}}


FIELDS = ("begin", "finish", "first", "moving", "done", "last")


def named():
    g = lambda kind, members, **kw: {"kind": kind, "members": members, "rate": kw.get("rate", "linear"),
                                      "lag": kw.get("lag"), "run_time": kw.get("run_time")}
    return [
        ("check: Succession(0.1, Succession(0.1, 0.1), 0.1)", {"group": g("Succession", [0.1, g("Succession", [0.1, 0.1]), 0.1])}),
        ("check: Succession(23/30, 23/30 (a ReplacementTransform there), 23/30)", {"group": g("Succession", [23 / 30, 23 / 30, 23 / 30])}),
        ("review: LaggedStart of 10 FadeIn at lag 0.1", {"group": g("LaggedStart", ["FadeIn"] * 10, lag=0.1)}),
        ("review: Succession(0.1, 0.2, 0.3)", {"group": g("Succession", [0.1, 0.2, 0.3])}),
        ("review: Succession(0.2, 0.7, 0.15, run_time=0.7)", {"group": g("Succession", [0.2, 0.7, 0.15], run_time=0.7)}),
        ("a Succession(0.2, 0.3) under 0.8 t beside a 1 s animation (its alpha passes 1 after its 0.5 s, unclipped)",
         {"group": g("Succession", [0.2, 0.3], rate="short (0.8 t)"), "beside": 1.0}),
        ("a Succession(0.2, 0.3) under 0.8 t alone (never reaches its last member's end; finish after the loop)",
         {"group": g("Succession", [0.2, 0.3], rate="short (0.8 t)")}),
    ]


def run_time(rng):
    c = rng.random()
    if c < 0.2:
        return float(f"{rng.randint(1, 40) * 5 / 100:.2f}")
    if c < 0.35:
        return float(f"{rng.randint(1, 20) / 10:.1f}")
    if c < 0.55:
        return rng.randint(1, 60) / 30
    if c < 0.62:
        return rng.randint(1, 30) / 15
    if c < 0.72:
        return rng.randint(1, 90) / 60
    if c < 0.8:
        return rng.randint(1, 6) / 3
    if c < 0.85:
        return float(rng.randint(1, 3))
    if c < 0.87:
        return 0.0
    return round(rng.uniform(0.01, 2.5), rng.choice([2, 3, 6, 17]))


def group(rng, depth):
    kind = rng.choice(list(KINDS))
    n = rng.choice([1, 2, 2, 3, 3, 3, 4, 4, 5, 6, 8, 10]) if depth == 0 else rng.randint(2, 4)
    members = [group(rng, 1) if depth == 0 and rng.random() < 0.12 else run_time(rng) for _ in range(n)]
    if all(m == 0.0 for m in members):
        members[0] = run_time(rng) or 0.5
    lag = None
    if kind == "LaggedStart":
        lag = rng.choice([0.05, 0.1, 0.2, 0.25, 0.3, 0.5, 1.0, 0.0, round(rng.uniform(0, 1), 3)])
    elif kind == "AnimationGroup" and rng.random() < 0.4:
        lag = rng.choice([0.1, 0.2, 0.5, 1.0])
    elif kind == "Succession" and rng.random() < 0.15:
        lag = rng.choice([0.5, 0.75])
    rt = run_time(rng) if rng.random() < 0.3 else None
    rt = rt if rt else None
    rate = "linear" if rng.random() < 0.6 else rng.choice(["smooth", "rush_into", "rush_from", "double_smooth", "ease_in_out_sine"])
    return {"kind": kind, "members": members, "rate": rate, "lag": lag, "run_time": rt}


def cases(n_random=3000, seed=20261212):
    rng = random.Random(seed)
    out = list(named())
    for i in range(n_random):
        spec = {"group": group(rng, 0)}
        if rng.random() < 0.12:
            spec["beside"] = run_time(rng) + rng.choice([0.5, 1.0, 1 / 30])
        out.append((f"random {i}", spec))
    return out


def main():
    config.dry_run, config.disable_caching = True, True
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height = 160, 90
    rows = []
    for name, spec in cases():
        row = {"name": name, "spec": spec, "fps": {}}
        try:
            for fps in FPS:
                row["fps"][str(fps)] = play(spec, fps)
            row["run_time"] = STATE["run_time"]
        except Exception as e:  # noqa: BLE001  a spec the release refuses is kept with its error
            row = {"name": name, "spec": spec, "error": f"{type(e).__name__}: {str(e)[:160]}"}
        rows.append(row)
    out = write("group_timings", rows, __file__)
    import json
    doc = json.loads(out.read_text())
    doc["member_fields"] = list(FIELDS)
    out.write_text(json.dumps(doc, separators=(",", ":"), sort_keys=True) + "\n")  # one line: 3,000 cases
    print(out, len(rows), "cases,", sum(1 for r in rows if "error" in r), "refused")


if __name__ == "__main__":
    main()
