"""Goldens of the composed parity set (C3 composite, "Parity registration"), made offline
with Manim CE 0.20.1.

Run with the pinned release's interpreter, never as a test:
    <manim venv>/bin/python -I tests/parity/generators/v10_composed.py [--render] [SCENE ...]
It runs each scene of tests/parity/scenes/registry.py at 30 fps, 1920 x 1080, checks the
scene has the registered number of frames, and at every registered frame records each
quantity's box as Manim's own objects give it (`measure.ink_box` over the members that
wear the colour). With no scene named it writes tests/parity/goldens/v10_composed.json.

`--render` also rasterises the registered frames as the release composes them (its
static image with the moving objects over it), reads them with `measure.read`, and
prints how far the reading lies from the geometry: the check that the registered
procedure recovers a position that is known. `--keep DIR` writes
those frames as PNG (outside the repository).
"""

import argparse
import json
import pathlib
import sys
import tempfile

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tests/parity"), str(ROOT / "tests/parity/scenes")]

import manim  # noqa: E402
from manim import config, tempconfig  # noqa: E402

import composed_manim  # noqa: E402
import measure  # noqa: E402
import registry  # noqa: E402

assert manim.__version__ == "0.20.1", manim.__version__
GENERATOR = "tests/parity/generators/v10_composed.py"
CODES = {"red": (255, 0, 0), "green": (0, 255, 0), "blue": (0, 0, 255), "white": (255, 255, 255)}


def named(colour):
    """The registered colour a Manim colour is, within two codes a channel, or None. (A rate
    function that leaves [0, 1] makes Manim interpolate a colour to itself a code off.)"""
    rgb = [round(255 * v) for v in colour.to_rgb()]
    return next((n for n, c in CODES.items() if max(abs(a - b) for a, b in zip(rgb, c)) <= 2), None)


def drawn_members(scene):
    """The paths a frame draws (a tracker has points and draws nothing)."""
    return [m for top in scene.mobjects for m in top.family_members_with_points()
            if isinstance(m, manim.VMobject)]


def boxes(scene, quantities):
    """Each quantity's box from the scene's objects as they stand: None where no member wears it."""
    members = drawn_members(scene)
    out = []
    for q in quantities:
        found = []
        for m in members:
            fill = m.get_fill_opacity() > 0 and named(m.get_fill_color()) == q["colour"]
            stroke = (m.get_stroke_opacity() > 0 and m.get_stroke_width() > 0
                      and named(m.get_stroke_color()) == q["colour"])
            if not (fill or stroke):
                continue
            opacity = max(m.get_fill_opacity() if fill else 0.0, m.get_stroke_opacity() if stroke else 0.0)
            box = measure.ink_box(m.get_subpaths(), filled=fill,
                                  stroke_width=m.get_stroke_width() * 0.01 if stroke else 0.0)
            if box is None:
                continue
            if "window" in q:
                x0, x1 = sorted((q["window"][0], q["window"][2]))
                y0, y1 = sorted((q["window"][1], q["window"][3]))
                inside = x0 <= box[0] and box[2] <= x1 and y0 <= box[1] and box[3] <= y1
                if not inside:
                    if box[2] > x0 and box[0] < x1 and box[3] > y0 and box[1] < y1:
                        raise SystemExit(f"{type(scene).__name__}: a {q['colour']} member straddles a window")
                    continue
            found.append((box, opacity))
        got = measure.union([b for b, _ in found])
        if got is not None:
            got["opacity"] = max(o for _, o in found)
            if got["opacity"] < measure.MIN_PLATEAU:
                got = None
        out.append(got)
    return out


def inside_frame(scene, name):
    """Every drawn member wears a registered colour and stays clear of the frame's edge."""
    gap = 2 * measure.PIXEL
    for m in drawn_members(scene):
        fill, stroke = m.get_fill_opacity() > 0, m.get_stroke_opacity() > 0 and m.get_stroke_width() > 0
        drawn = ({named(m.get_fill_color())} if fill else set()) | ({named(m.get_stroke_color())} if stroke else set())
        if None in drawn:
            raise SystemExit(f"{name}: a member wears a colour that is not registered")
        if m.cap_style != manim.CapStyleType.AUTO or m.joint_type != manim.LineJointType.AUTO:
            # the release's one drawing state would carry it to later strokes, frame after frame
            raise SystemExit(f"{name}: a member has a cap or joint style of its own")
        box = measure.ink_box(m.get_subpaths(), filled=fill, stroke_width=m.get_stroke_width() * 0.01 if stroke else 0.0)
        if drawn and (box[0] < -config.frame_width / 2 + gap or box[2] > config.frame_width / 2 - gap
                      or box[1] < -4 + gap or box[3] > 4 - gap):
            raise SystemExit(f"{name}: ink reaches the frame's edge")


def unmixed(image, name, k):
    """No pixel mixes two inks: at most one primary is lit, or all three equally (white)."""
    rgb = image[:, :, :3].astype(int)
    lit = (rgb > 2).sum(axis=2)
    grey = (rgb.max(axis=2) - rgb.min(axis=2)) <= 1
    mixed = int(((lit > 1) & ~grey).sum())
    if mixed:
        raise SystemExit(f"{name}: {mixed} pixels of frame {k} mix two inks")


def run(entry, render=False, keep=None):
    cls = getattr(composed_manim, entry["scene"])
    registered = entry["frames"]["registered"]
    want = set(range(entry["frames"]["count"])) if registered == "all" else set(registered)
    case = {"scene": entry["scene"], "frames": entry["frames"]["count"], "registered": sorted(want),
            "quantities": entry["quantities"], "geometry": []}
    if render:
        case["measured"] = []
    with tempfile.TemporaryDirectory() as media, tempconfig({
            "pixel_width": measure.WIDTH, "pixel_height": measure.HEIGHT, "frame_rate": registry.FPS,
            "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR",
            "progress_bar": "none", "background_color": manim.BLACK}):
        scene = cls()
        renderer = scene.renderer
        draw, save_static, state = renderer.update_frame, renderer.save_static_frame_data, {"k": 0, "static": False}

        def update_frame(scene_, mobjects=None, **kwargs):
            """Rasterise only what is read, and then as the release does: the static image
            at a play's start, a wait's one frame, and the registered frames."""
            if render and (state["static"] or state["k"] in want or scene.is_current_animation_frozen_frame()):
                draw(scene_, mobjects, **kwargs)

        def save_static_frame_data(scene_, static_mobjects):
            state["static"] = True
            try:
                return save_static(scene_, static_mobjects)
            finally:
                state["static"] = False

        def add_frame(frame, num_frames=1):
            renderer.time += num_frames * (1 / renderer.camera.frame_rate)  # the release's clock, kept
            for k in range(state["k"], state["k"] + num_frames):
                if k not in want:
                    continue
                inside_frame(scene, entry["scene"])
                case["geometry"].append(boxes(scene, entry["quantities"]))
                if render:
                    image = np.array(frame)  # what the release would write for this frame
                    unmixed(image, entry["scene"], k)
                    case["measured"].append([measure.read(image, q["colour"], q.get("window"))
                                             for q in entry["quantities"]])
                    if keep:
                        measure.write_png(pathlib.Path(keep) / f"{entry['scene']}-{k:04d}.png", image[:, :, :3])
            state["k"] += num_frames

        play, plays = renderer.play, []

        def counted(scene_, *a, **k):
            start = state["k"]
            play(scene_, *a, **k)
            plays.append(state["k"] - start)

        renderer.add_frame, renderer.play = add_frame, counted
        renderer.update_frame, renderer.save_static_frame_data = update_frame, save_static_frame_data
        scene.render()
    if state["k"] != entry["frames"]["count"]:
        raise SystemExit(f"{entry['scene']}: {state['k']} frames, registered {entry['frames']['count']}")
    if "plays" in entry:  # Manim's frame clock: the frames of each play and wait are registered
        if plays != entry["plays"]:
            raise SystemExit(f"{entry['scene']}: plays of {plays} frames, registered {entry['plays']}")
        case["clock"], case["plays"] = entry["clock"], plays
    return case


def compare(case):
    """The worst distance, in pixels, between a reading and the geometry, and its frame."""
    worst, where, misses, n = 0.0, None, 0, 0
    for k, known, got in zip(case["registered"], case["geometry"], case["measured"]):
        for q, a, b in zip(case["quantities"], known, got):
            if a is None and b is None:
                continue
            if a is None or b is None:
                misses += 1
                continue
            n += 1
            d = measure.worst(a, b)
            if d > worst:
                worst, where = d, (k, q.get("name", q["colour"]))
            if "level" in q and (b["level"] is None or abs(b["level"] - q["level"]) > 1):
                raise SystemExit(f"{case['scene']}: {q.get('name')} reads {b['level']}, registered {q['level']} +- 1")
    return worst, where, misses, n


def rounded(case):
    def r(v):
        return None if v is None else {k: round(x, 9) for k, x in v.items()}

    out = dict(case, geometry=[[r(v) for v in f] for f in case["geometry"]])
    if "measured" in case:
        out["measured"] = [[r(v) for v in f] for f in case["measured"]]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("scenes", nargs="*")
    ap.add_argument("--render", action="store_true")
    ap.add_argument("--keep")
    args = ap.parse_args()
    entries = [registry.BY_NAME[s] for s in args.scenes] or registry.ALL
    cases = []
    for e in entries:
        case = run(e, render=args.render, keep=args.keep)
        cases.append(rounded(case))
        line = f"{e['scene']}: {case['frames']} frames, {len(case['registered'])} registered"
        if args.render:
            worst, where, misses, n = compare(case)
            line += f"; {n} readings, worst {worst:.3f} px from geometry at {where}, {misses} without a pair"
            for q, b in zip(case["quantities"], case["measured"][0]):
                if "level" in q:
                    line += f"; {q['name']} reads {b['level']:.0f}"
        print(line, flush=True)
    if not args.scenes and not args.render:
        out = ROOT / "tests/parity/goldens/v10_composed.json"
        out.write_text(json.dumps({"manim": manim.__version__, "generator": GENERATOR, "fps": registry.FPS,
                                   "pixel": measure.PIXEL, "cases": cases}, separators=(",", ":")) + "\n")
        print("wrote", out.relative_to(ROOT), out.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
