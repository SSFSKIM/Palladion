#!/usr/bin/env python3
"""Dump the exact per-frame Cairo paint list of a real Manim CE 0.20.1 scene.

Runs a scene from the owner's Manim reference set with the stock Cairo renderer at
1920x1080 / 60 fps and records, for each frame of a window inside one chosen `play`, every
VMobject Cairo paints, in paint order: background stroke, fill, stroke. Paths are read back
from the Cairo context (`copy_path`) and mapped to device pixels with the context's own
matrix, so they are exactly what Cairo rasterised. Manim composes a frame from a cached
image of the play's static mobjects plus the moving ones painted on top; the dump keeps
that order (static list first, then moving).

Usage (from the manim venv, TeX on PATH):
  python capture.py --workdir <copy of the scene source> --scene S05_SplitAtSign \
      --play-run-time 3.5 --offset 40 --count 120 --out capture.json.gz --png-dir <dir>
"""
import argparse
import gzip
import json
import os
import sys

import cairo
import numpy as np

ap = argparse.ArgumentParser()
ap.add_argument("--workdir", required=True)
ap.add_argument("--scene", required=True)
ap.add_argument("--play-run-time", type=float, required=True, help="run_time kwarg identifying the target play")
ap.add_argument("--offset", type=int, default=0, help="frames into the target play where the window starts")
ap.add_argument("--count", type=int, default=120)
ap.add_argument("--out", required=True)
ap.add_argument("--png-dir", required=True)
ap.add_argument("--video", default="")
ap.add_argument("--scene-file", default="scenes.py")
args = ap.parse_args()

os.chdir(args.workdir)
sys.path.insert(0, args.workdir)

import manim  # noqa: E402
from manim import config, tempconfig  # noqa: E402
from manim.camera.camera import Camera  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402
from manim.mobject.types.vectorized_mobject import VMobject  # noqa: E402

JOIN = {cairo.LINE_JOIN_MITER: "miter", cairo.LINE_JOIN_ROUND: "round", cairo.LINE_JOIN_BEVEL: "bevel"}
CAP = {cairo.LINE_CAP_BUTT: "butt", cairo.LINE_CAP_ROUND: "round", cairo.LINE_CAP_SQUARE: "square"}

state = {
    "record": False,      # build item dicts for draws (static capture or target play)
    "sink": None,         # list receiving items
    "static": [],         # items of the current play's static image
    "base": [],           # items already in the frame buffer when moving mobjects are painted
    "frame": 0,           # scene frame counter (frames written)
    "target_start": None,
    "frames": [],
    "non_vmobject": {},
    "joins": {}, "caps": {}, "miter_limits": set(),
    "gradients": 0, "even_odd": 0,
}


def r4(v):
    return round(float(v), 4)


def c255(rgba):
    return [int(round(float(c) * 255)) for c in rgba]


def device_path(ctx):
    subpaths, closed = [], []
    cur = None
    start = None
    for kind, pts in ctx.copy_path():
        if kind == cairo.PATH_MOVE_TO:
            if cur is not None and len(cur) > 2:
                subpaths.append(cur)
                closed.append(False)
            x, y = ctx.user_to_device(*pts)
            cur = [r4(x), r4(y)]
            start = (x, y)
        elif kind == cairo.PATH_CURVE_TO:
            for i in range(0, 6, 2):
                x, y = ctx.user_to_device(pts[i], pts[i + 1])
                cur += [r4(x), r4(y)]
        elif kind == cairo.PATH_LINE_TO:
            x0, y0 = cur[-2], cur[-1]
            x, y = ctx.user_to_device(*pts)
            cur += [r4(x0 + (x - x0) / 3), r4(y0 + (y - y0) / 3), r4(x0 + 2 * (x - x0) / 3), r4(y0 + 2 * (y - y0) / 3), r4(x), r4(y)]
        elif kind == cairo.PATH_CLOSE_PATH:
            if cur is not None and len(cur) > 2:
                subpaths.append(cur)
                closed.append(True)
            cur = None  # cairo appends a MOVE_TO after CLOSE_PATH
    if cur is not None and len(cur) > 2:
        subpaths.append(cur)
        closed.append(False)
    return subpaths, closed


def paint(cam, ctx, vm, rgbas):
    rgbas = np.asarray(rgbas)
    if len(rgbas) == 1 or np.allclose(rgbas, rgbas[0]):
        c = c255(rgbas[0])
        return ({"rgba": c}, c[3] > 0)
    pts = cam.transform_points_pre_display(vm, vm.get_gradient_start_and_end_points())
    (x0, y0), (x1, y1) = (ctx.user_to_device(*p[:2]) for p in pts)
    offs = np.linspace(0, 1, len(rgbas))
    state["gradients"] += 1
    return ({"gradient": {"x0": r4(x0), "y0": r4(y0), "x1": r4(x1), "y1": r4(y1),
                          "stops": [[r4(o), c255(c)] for o, c in zip(offs, rgbas)]}},
            any(c[3] > 0 for c in rgbas))


orig_display_vectorized = Camera.display_vectorized


def display_vectorized(self, vm, ctx):
    if not state["record"]:
        return orig_display_vectorized(self, vm, ctx)
    self.set_cairo_context_path(ctx, vm)
    subpaths, closed = device_path(ctx)
    name = type(vm).__name__
    if ctx.get_fill_rule() != cairo.FILL_RULE_WINDING:
        state["even_odd"] += 1
    items = []
    for kind, bg in (("stroke", True), ("fill", False), ("stroke", False)):
        if kind == "stroke":
            w = vm.get_stroke_width(bg)
            self.apply_stroke(ctx, vm, background=bg)
            if w == 0:
                continue
            p, visible = paint(self, ctx, vm, vm.get_stroke_rgbas(bg))
            j, c = JOIN[ctx.get_line_join()], CAP[ctx.get_line_cap()]
            state["joins"][j] = state["joins"].get(j, 0) + 1
            state["caps"][c] = state["caps"].get(c, 0) + 1
            state["miter_limits"].add(ctx.get_miter_limit())
            # Cairo line width is in user (Manim) units; the device matrix is uniform (135 px/unit at 1080p)
            wpx = ctx.user_to_device_distance(ctx.get_line_width(), 0)[0]
            if visible and subpaths:
                it = {"mob": name, "kind": "stroke", "subpaths": subpaths, "closed": closed, "width": r4(wpx), "join": j, "cap": c}
                if bg:
                    it["background"] = True
                it.update(p)
                items.append(it)
        else:
            self.apply_fill(ctx, vm)
            p, visible = paint(self, ctx, vm, vm.get_fill_rgbas())
            if visible and subpaths:
                it = {"mob": name, "kind": "fill", "subpaths": subpaths, "closed": closed}
                it.update(p)
                items.append(it)
    state["sink"].extend(items)
    return self


Camera.display_vectorized = display_vectorized

orig_capture = Camera.capture_mobjects


def capture_mobjects(self, mobjects, **kw):
    if state["record"]:
        for m in self.get_mobjects_to_display(mobjects, **kw):
            if not isinstance(m, VMobject):
                n = type(m).__name__
                state["non_vmobject"][n] = state["non_vmobject"].get(n, 0) + 1
    return orig_capture(self, mobjects, **kw)


Camera.capture_mobjects = capture_mobjects

orig_play = CairoRenderer.play


def play(self, scene, *a, **kw):
    if state["target_start"] is None and abs(kw.get("run_time", -1) - args.play_run_time) < 1e-9:
        state["target_start"] = state["frame"]
        print(f"[capture] target play starts at scene frame {state['frame']}", flush=True)
    return orig_play(self, scene, *a, **kw)


CairoRenderer.play = play

orig_save_static = CairoRenderer.save_static_frame_data


def save_static(self, scene, static_mobjects):
    sink = []
    state["sink"], state["record"] = sink, True
    try:
        r = orig_save_static(self, scene, static_mobjects)
    finally:
        state["record"] = False
    state["static"] = sink if self.static_image is not None else []
    return r


CairoRenderer.save_static_frame_data = save_static

orig_update_frame = CairoRenderer.update_frame


def in_target():
    ts = state["target_start"]
    return ts is not None and ts + args.offset - 1 <= state["frame"] < ts + args.offset + args.count


def update_frame(self, scene, mobjects=None, *a, **kw):
    if state["record"]:  # inside save_static_frame_data
        return orig_update_frame(self, scene, mobjects, *a, **kw)
    state["base"] = list(state["static"]) if self.static_image is not None else []
    state["cur"] = []
    state["sink"], state["record"] = state["cur"], in_target()
    try:
        return orig_update_frame(self, scene, mobjects, *a, **kw)
    finally:
        state["record"] = False


CairoRenderer.update_frame = update_frame

orig_add_frame = CairoRenderer.add_frame


def add_frame(self, frame, num_frames=1):
    if self.skip_animations:
        return orig_add_frame(self, frame, num_frames)
    for _ in range(num_frames):
        ts = state["target_start"]
        if ts is not None:
            rel = state["frame"] - ts - args.offset
            if 0 <= rel < args.count:
                state["frames"].append({"frame": state["frame"], "items": state["base"] + state.get("cur", [])})
                if rel in (0, args.count // 2, args.count - 1):
                    from PIL import Image
                    Image.fromarray(np.asarray(frame)[:, :, :3]).save(os.path.join(args.png_dir, f"manim_frame{state['frame']:05d}.png"))
                if rel == args.count - 1:
                    write_out(self)
        state["frame"] += 1
    return orig_add_frame(self, frame, num_frames)


CairoRenderer.add_frame = add_frame


def write_out(renderer):
    cam = renderer.camera
    bg = c255(list(cam.background_color.to_rgb()) + [cam.background_opacity])
    joins, caps = state["joins"], state["caps"]
    out = {
        "manim_version": manim.__version__,
        "video": args.video,
        "scene_file": args.scene_file,
        "scene_class": args.scene,
        "frame_window": [state["frames"][0]["frame"], state["frames"][-1]["frame"]],
        "fps": int(config.frame_rate),
        "canvas": [cam.pixel_width, cam.pixel_height],
        "background_rgba": bg,
        "stroke_cap": max(caps, key=caps.get) if caps else "butt",
        "stroke_join": max(joins, key=joins.get) if joins else "miter",
        "notes": {
            "paint_order": "per frame: the play's static image (painted once at play start) then the moving mobjects, as Manim's Cairo renderer composes it",
            "stroke_width": "Cairo line width (Manim stroke_width * 0.01 Manim units) mapped through the device matrix: px = stroke_width * 1.35 at 1080p",
            "miter_limits": sorted(state["miter_limits"]),
            "joins_seen": joins, "caps_seen": caps,
            "gradient_paints": state["gradients"],
            "even_odd_items": state["even_odd"],
            "non_vmobjects_skipped": state["non_vmobject"],
            "target_play": f"the play with run_time={args.play_run_time}; window starts {args.offset} frames into it (scene frame {state['target_start'] + args.offset})",
            "coordinates": "device pixels at 1920x1080, y down; subpaths are [x0,y0, c1x,c1y,c2x,c2y,x1,y1, ...] cubic Beziers; closed[i] marks a Cairo close_path",
        },
        "frames": state["frames"],
    }
    with gzip.open(args.out, "wt") as f:
        json.dump(out, f, separators=(",", ":"))
    print(f"[capture] wrote {len(state['frames'])} frames to {args.out}", flush=True)
    raise SystemExit(0)


os.makedirs(args.png_dir, exist_ok=True)
with tempconfig({"pixel_width": 1920, "pixel_height": 1080, "frame_rate": 60, "disable_caching": True,
                 "write_to_movie": False, "save_last_frame": False, "media_dir": os.path.join(args.workdir, "media_capture"),
                 "verbosity": "WARNING", "progress_bar": "none"}):
    import scenes  # noqa: E402
    getattr(scenes, args.scene)().render()
print("[capture] scene ended before the window was complete", flush=True)
sys.exit(1)
