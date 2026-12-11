#!/usr/bin/env python3
"""Run one Manim CE 0.20.1 scene without rasterizing and classify what changes per frame.

    <python with manim==0.20.1> -B dryrun.py --script S --scene C --fps 30 --res 1920x1080 \
        --media DIR --out OUT.json

Every animation's per-frame interpolation runs exactly as in a render (Scene.play_internal and
its time progression are untouched); only the CairoRenderer's rasterizing and writing are
replaced. A frame is captured where the renderer would have rendered one: each step of
play_internal (CairoRenderer.render) and each frame of a frozen wait (freeze_current_frame,
int(duration * fps) identical frames), and only when the renderer is not skipping. So the
frames counted are the frames of the rendered video.

At each frame, the draw list is what the scene's camera would draw (Camera.get_mobjects_to_display
over scene.mobjects + foreground_mobjects: the family members with points, in draw order). A
VMobject is *drawn* when one of its paints is visible: fill alpha > 0, or stroke alpha > 0 with
stroke width > 0, or background stroke likewise (alphas in float32; Manim's rgba alpha already
holds the opacity). Each drawn VMobject is classified against its own last snapshot (the last
frame in which it was in the draw list, drawn or not):

  new        never seen before with points (its geometry would be uploaded once);
  unchanged  points equal within 1e-9 x its size, paint equal;
  style      points equal, paint (rgba, stroke widths, sheen) differs;
  translate / similarity / affine
             points differ and are an affine image of the old ones (least-squares fit,
             max residual <= 1e-9 x size); the three are sub-kinds of class 3;
  nonaffine  same point count, not an affine image (class 4);
  count      point count changed (class 5).

Each changed drawn VMobject is attributed to what changed it: the leaf animation of the current
play whose mobject family holds it (labelled by the nearest Manim-defined class in its MRO; a
script-defined subclass gets a trailing '*'), else an updater on it or an ancestor (labelled by
the updater's origin), else 'other'. On a play's first frame the change since the previous frame
is split by a snapshot taken right after the previous play finished: a change made by the
previous play's finish/clean-up is labelled 'finish:<that play's label>', one made after it by
the current play's begin (or updaters at t=0) gets that label, and the rest 'between-plays'.
No name, string or identifier of the scene's script is recorded: labels are Manim's own names.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import os
import sys
import time
import traceback
import weakref
from collections import defaultdict
from pathlib import Path

import numpy as np

REL_TOL = 1e-9
PAINT_TOL = 1e-9  # absolute, on rgba components in [0, 1] and stroke widths
GENERIC_GROUPS = {"AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession"}


def manim_label(obj_or_cls) -> str:
    cls = obj_or_cls if isinstance(obj_or_cls, type) else type(obj_or_cls)
    for k in cls.__mro__:
        mod = getattr(k, "__module__", "") or ""
        if mod == "manim" or mod.startswith("manim."):
            return k.__name__ if k is cls else k.__name__ + "*"
    return "?"


def updater_label(f) -> str:
    g = getattr(f, "func", f)  # functools.partial
    q = getattr(g, "__qualname__", "") or ""
    mod = getattr(g, "__module__", "") or ""
    if q.startswith("always_redraw"):
        return "updater:always_redraw"
    if q.startswith("turn_animation_into_updater"):
        return "updater:animation_as_updater"
    if mod.startswith("manim"):
        head = q.split(".")[0]
        return "updater:manim." + head
    return "updater:script"


def leaf_animation_map(animations):
    """id(mobject) -> label, leaves overriding the groups that hold them."""
    from manim.animation.composition import AnimationGroup

    m: dict[int, str] = {}

    def walk(anim, inherited):
        lab = manim_label(anim)
        if lab == "_MethodAnimation":
            lab = ".animate"
        if isinstance(anim, AnimationGroup):
            base = lab.rstrip("*")
            inh = inherited if (base in GENERIC_GROUPS and not lab.endswith("*")) else (inherited or lab)
            if not inh:
                for mob in anim.mobject.get_family():
                    m.setdefault(id(mob), lab)
            for a in anim.animations:
                walk(a, inh)
            return
        label = inherited or lab
        mob = getattr(anim, "mobject", None)
        if mob is not None:
            for x in mob.get_family():
                m[id(x)] = label
        # a replacement target enters the scene at the animation's clean-up
        tgt = getattr(anim, "target_mobject", None)
        if tgt is not None and hasattr(tgt, "get_family"):
            for x in tgt.get_family():
                m.setdefault(id(x), label)

    for a in animations or []:
        walk(a, None)
    return m


class Snap:
    __slots__ = ("ref", "pts", "paint", "widths", "vis")

    def __init__(self, mob):
        self.ref = weakref.ref(mob)
        self.pts = np.array(mob.points, dtype=np.float64)
        fill = np.array(mob.fill_rgbas)
        stroke = np.array(mob.stroke_rgbas)
        bg = np.array(mob.background_stroke_rgbas)
        sw = float(mob.stroke_width)
        bgw = float(mob.background_stroke_width)
        sheen = (float(getattr(mob, "sheen_factor", 0.0)), tuple(np.ravel(getattr(mob, "sheen_direction", ()))))
        self.paint = (fill, stroke, bg, sheen)
        self.widths = (sw, bgw)
        fa = fill[:, 3].astype(np.float32) if fill.size else np.zeros(0, np.float32)
        sa = stroke[:, 3].astype(np.float32) if stroke.size else np.zeros(0, np.float32)
        ba = bg[:, 3].astype(np.float32) if bg.size else np.zeros(0, np.float32)
        self.vis = (bool((fa > 0).any()), bool((sa > 0).any()) and sw > 0, bool((ba > 0).any()) and bgw > 0)

    @property
    def drawn(self):
        return any(self.vis)

    def paint_equal(self, o, tol=0.0):
        """Paint (rgbas, sheen, stroke widths) equal, exactly or within an absolute tolerance."""
        a, b = self.paint, o.paint
        for x, y in zip(a[:3], b[:3]):
            if x.shape != y.shape:
                return False
            if not np.array_equal(x, y) and not (tol and np.abs(x - y).max() <= tol):
                return False
        if a[3] != b[3]:
            return False
        if tol:
            return all(abs(u - v) <= tol for u, v in zip(self.widths, o.widths))
        return self.widths == o.widths

    def paint_equal32(self, o):
        a, b = self.paint, o.paint
        for x, y in zip(a[:3], b[:3]):
            if x.shape != y.shape or not np.array_equal(x.astype(np.float32), y.astype(np.float32)):
                return False
        return a[3] == b[3] and self.widths32() == o.widths32()

    def widths32(self):
        return tuple(np.float32(w) for w in self.widths)


def size_of(p0, p1):
    s = 0.0
    for p in (p0, p1):
        if len(p):
            s = max(s, float(np.ptp(p, axis=0).max()))
    return max(s, 1e-3)


def geom_class(p0, p1):
    """-> (kind, residual/scale). p0, p1 same shape and not exactly equal."""
    scale = size_of(p0, p1)
    tol = REL_TOL * scale
    d = p1 - p0
    if np.abs(d).max() <= tol:
        return "noise", float(np.abs(d).max() / scale)
    if np.abs(d - d[0]).max() <= tol:
        return "translate", float(np.abs(d - d[0]).max() / scale)
    c0, c1 = p0.mean(0), p1.mean(0)
    A, B = p0 - c0, p1 - c1
    # similarity (rotation/reflection + uniform scale + translation): closed-form Umeyama fit,
    # which, unlike reading the general fit's linear part, is well defined for collinear points
    U, S, Vt = np.linalg.svd(A.T @ B)
    va = float((A * A).sum())
    if va > 0:
        Rm = U @ Vt
        sc = float(S.sum()) / va
        rs = float(np.abs(sc * (A @ Rm) - B).max())
        if rs <= tol:
            return "similarity", rs / scale
    L, *_ = np.linalg.lstsq(A, B, rcond=None)
    res = float(np.abs(A @ L - B).max())
    if res <= tol:
        return "affine", res / scale
    return "nonaffine", res / scale


def mech_hint(label: str) -> str:
    lab = label.split(":", 1)[1] if label.startswith("finish:") else label
    if lab.startswith("updater:"):
        return "updater"
    if lab in ("between-plays", "other"):
        return "outside"
    return "animation"


CLASSES = ["new", "unchanged", "style", "translate", "similarity", "affine", "nonaffine", "count"]


class Recorder:
    def __init__(self):
        self.scene = None
        self.snaps: dict[int, Snap] = {}
        self.prev_drawn: list[int] = []
        self.prev_cam = None
        self.frames = []  # compact per-frame records
        self.attr = defaultdict(lambda: [0, 0])  # (class, label, boundary) -> [draw-frames, points]
        self.resid_hist = defaultdict(int)  # log10(res/scale) bucket for same-count changes
        self.cur_map: dict[int, str] = {}
        self.prev_map: dict[int, str] = {}
        self.post_finish: dict[int, Snap] | None = None
        self.play_idx = -1
        self.cur_is_wait = False
        self.frame_in_play = 0
        self.n_plays = 0
        self.n_frozen_waits = 0
        self.n_live_waits = 0
        self.img_frames = 0
        self.mobject_kinds = defaultdict(int)  # Manim class of drawn VMobjects, draw-frames
        self.tex_compiles = 0
        self.tex_fallbacks = 0
        self.geo_kinds = defaultdict(int)  # (class, updater|animation|other, Manim class) -> draw-frames
        self.label_ids: dict[str, int] = {}
        self.frame_labels = []  # per frame record: label ids of its new/class-4/class-5 draws
        self.text_renders = 0

    # ---------------------------------------------------------------- hooks
    def on_begin(self, scene):
        from manim.animation.animation import Wait

        self.prev_map = self.cur_map
        self.cur_map = leaf_animation_map(scene.animations)
        self.play_idx += 1
        self.frame_in_play = 0
        anims = scene.animations or []
        self.cur_is_wait = len(anims) == 1 and isinstance(anims[0], Wait)
        if self.cur_is_wait:
            if getattr(anims[0], "is_static_wait", False):
                self.n_frozen_waits += 1
            else:
                self.n_live_waits += 1
        self.n_plays += 1

    def on_play_end(self, scene):
        # state right after finish()/clean_up_from_scene() and the post-play update_mobjects(0)
        snaps = {}
        for m in self._draw_list(scene):
            if self._is_vm(m):
                snaps[id(m)] = Snap(m)
        self.post_finish = snaps

    # ---------------------------------------------------------------- helpers
    @staticmethod
    def _is_vm(m):
        from manim.mobject.types.vectorized_mobject import VMobject

        return isinstance(m, VMobject)

    def _draw_list(self, scene):
        from manim.utils.iterables import list_update

        mobs = list_update(scene.mobjects, scene.foreground_mobjects)
        return scene.camera.get_mobjects_to_display(mobs)

    def _parents(self, scene):
        par = {}
        stack = list(scene.mobjects) + list(scene.foreground_mobjects)
        seen = set()
        while stack:
            m = stack.pop()
            if id(m) in seen:
                continue
            seen.add(id(m))
            for c in m.submobjects:
                par.setdefault(id(c), m)
                stack.append(c)
        return par

    def _cam_state(self, scene):
        cam = scene.camera
        vals = []
        for g in ("get_phi", "get_theta", "get_gamma", "get_zoom", "get_focal_distance"):
            f = getattr(cam, g, None)
            if f:
                try:
                    vals.append(float(f()))
                except Exception:
                    pass
        fc = getattr(cam, "frame_center", None)
        if fc is not None:
            vals.extend(np.ravel(fc).tolist())
        fr = getattr(cam, "frame", None)
        if fr is not None and hasattr(fr, "points"):
            vals.extend(np.ravel(fr.points).tolist())
        for a in ("frame_width", "frame_height"):
            v = getattr(cam, a, None)
            if isinstance(v, (int, float)):
                vals.append(float(v))
        return tuple(vals)

    def _label(self, m, par, boundary, last: Snap | None, cur: Snap):
        mid = id(m)
        if boundary and self.post_finish is not None:
            pf = self.post_finish.get(mid)
            changed_by_finish = False
            if last is None:
                changed_by_finish = pf is not None  # appeared at finish (e.g. a replacement target)
            elif pf is not None and pf.ref() is m:
                changed_by_finish = not (
                    pf.pts.shape == last.pts.shape and np.array_equal(pf.pts, last.pts) and pf.paint_equal(last)
                )
            if changed_by_finish:
                return "finish:" + self._base_label(m, par, self.prev_map)
            if mid in self.cur_map:
                return self.cur_map[mid]
            up = self._updater_label(m, par)
            return up or "between-plays"
        return self._base_label(m, par, self.cur_map)

    def _base_label(self, m, par, amap):
        if id(m) in amap:
            return amap[id(m)]
        return self._updater_label(m, par) or "other"

    def _updater_label(self, m, par):
        a = m
        hops = 0
        while a is not None and hops < 64:
            ups = getattr(a, "updaters", None)
            if ups:
                return updater_label(ups[0])
            a = par.get(id(a))
            hops += 1
        if self.scene is not None and getattr(self.scene, "updaters", None):
            return "updater:scene"
        return None

    # ---------------------------------------------------------------- capture
    def capture(self, scene, rep):
        boundary = self.frame_in_play == 0
        self.frame_in_play += 1
        dl = self._draw_list(scene)
        par = None
        counts = dict.fromkeys(CLASSES, 0)
        pts4 = pts5 = ptsnew = 0
        drawn_ids = []
        n_noise = 0
        all_eq64 = True   # every drawn VMobject's points and paint bit-identical (float64)
        all_eq32 = True   # ... identical once rounded to float32
        geom32 = True     # every drawn VMobject seen before, points and stroke widths identical in float32
        comp_same = True  # every drawn VMobject's per-paint visibility (fill/stroke/background) unchanged
        img = 0
        geo_labels = set()
        new_snaps = {}
        for m in dl:
            if not self._is_vm(m):
                img += 1
                continue
            s = Snap(m)
            new_snaps[id(m)] = s
            if not s.drawn:
                continue
            drawn_ids.append(id(m))
            last = self.snaps.get(id(m))
            if last is not None and last.ref() is not m:
                last = None
            n = len(s.pts)
            if last is None:
                cls = "new"
                ptsnew += n
                all_eq64 = all_eq32 = geom32 = False
            elif last.pts.shape != s.pts.shape:
                cls = "count"
                pts5 += n
                all_eq64 = all_eq32 = geom32 = False
            else:
                eq64 = np.array_equal(last.pts, s.pts)
                eq32 = eq64 or np.array_equal(last.pts.astype(np.float32), s.pts.astype(np.float32))
                peq64 = last.paint_equal(s)
                peq32 = peq64 or last.paint_equal32(s)
                if not (eq64 and peq64):
                    all_eq64 = False
                if not (eq32 and peq32):
                    all_eq32 = False
                if not eq32 or last.widths32() != s.widths32():
                    geom32 = False
                if last.vis != s.vis:
                    comp_same = False
                if eq64:
                    kind = "same"
                else:
                    kind, r = geom_class(last.pts, s.pts)
                    if kind not in ("noise", "translate"):
                        b = int(np.floor(np.log10(max(r, 1e-18))))
                        self.resid_hist[max(b, -18)] += 1
                if kind in ("same", "noise"):
                    if kind == "noise":
                        n_noise += 1
                    if peq64:
                        cls = "unchanged"
                    elif last.paint_equal(s, tol=PAINT_TOL):
                        cls = "unchanged"
                        n_noise += 1
                    else:
                        cls = "style"
                elif kind == "nonaffine":
                    cls = "nonaffine"
                    pts4 += n
                else:
                    cls = kind
            counts[cls] += 1
            self.mobject_kinds[manim_label(m)] += 1
            if cls != "unchanged":
                if par is None:
                    par = self._parents(scene)
                lab = self._label(m, par, boundary, last, s)
                rec = self.attr[(cls, lab, int(boundary))]
                rec[0] += 1
                rec[1] += n
                if cls in ("new", "nonaffine", "count"):
                    self.geo_kinds[(cls, mech_hint(lab), manim_label(m))] += 1
                    geo_labels.add(self.label_ids.setdefault(lab, len(self.label_ids)))
        cam = self._cam_state(scene)
        cam_changed = self.prev_cam is not None and cam != self.prev_cam
        prev_set = set(self.prev_drawn)
        cur_set = set(drawn_ids)
        disappeared = len(prev_set - cur_set)
        order_same = drawn_ids == self.prev_drawn
        changed_draws = len(drawn_ids) - counts["unchanged"]
        static64 = order_same and all_eq64 and not cam_changed
        static32 = order_same and all_eq32 and not cam_changed
        static_tol = order_same and changed_draws == 0 and not cam_changed
        # the lead's metric: a frame that differs (float32) whose draw list, points and stroke
        # widths are identical (float32), so only paint changed
        paint_only = (not static32) and order_same and geom32 and not cam_changed
        paint_only_comp = paint_only and comp_same
        self.frames.append([
            1, len(drawn_ids), *[counts[c] for c in CLASSES], pts4, pts5, ptsnew, disappeared,
            int(static64), int(static32), int(static_tol), int(paint_only), int(paint_only_comp),
            int(cam_changed), int(boundary), self.play_idx, int(self.cur_is_wait), img, n_noise,
        ])
        self.frame_labels.append(sorted(geo_labels))
        if rep > 1:
            # the remaining frames of a frozen wait: identical to this one
            self.frames.append([
                rep - 1, len(drawn_ids), 0, len(drawn_ids), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                1, 1, 1, 0, 0, 0, 0, self.play_idx, int(self.cur_is_wait), img, 0,
            ])
            self.frame_labels.append([])
        if img:
            self.img_frames += rep
        # keep snapshots of mobjects not in this frame's list (they may be re-added) while alive
        for k, v in self.snaps.items():
            if k not in new_snaps and v.ref() is not None:
                new_snaps[k] = v
        self.snaps = new_snaps
        self.prev_drawn = drawn_ids
        self.prev_cam = cam


FRAME_FIELDS = ["rep", "draws", *CLASSES, "pts_nonaffine", "pts_count", "pts_new", "disappeared",
                "static64", "static32", "static_tol", "paint_only", "paint_only_comp", "cam_changed",
                "boundary", "play", "is_wait", "img", "noise"]


def install(rec: Recorder):
    from manim.renderer.cairo_renderer import CairoRenderer
    from manim.scene.scene import Scene

    orig_init_scene = CairoRenderer.init_scene

    def init_scene(self, scene):
        orig_init_scene(self, scene)
        self._fv_scene = scene
        rec.scene = scene

    def render(self, scene, t, moving_mobjects=None):
        if self.skip_animations:
            return
        rec.capture(scene, 1)
        self.time += 1 / self.camera.frame_rate

    def freeze_current_frame(self, duration):
        if self.skip_animations:
            return
        dt = 1 / self.camera.frame_rate
        n = int(duration / dt)
        if n > 0:
            rec.capture(self._fv_scene, n)
        self.time += n * dt

    def update_frame(self, *a, **k):
        return None

    def get_frame(self):
        return None

    def save_static_frame_data(self, scene, static_mobjects):
        self.static_image = None
        return None

    def scene_finished(self, scene):
        return None

    orig_play = CairoRenderer.play

    def play(self, scene, *args, **kwargs):
        orig_play(self, scene, *args, **kwargs)
        if not self.skip_animations:
            rec.on_play_end(scene)

    orig_begin = Scene.begin_animations

    def begin_animations(self):
        orig_begin(self)
        rec.on_begin(self)

    def add_sound(self, *a, **k):
        return None

    import manim.mobject.text.tex_mobject as tm
    from manim import config
    import manim.utils.tex_file_writing as tfw
    import manimpango

    orig_compile = tfw.compile_tex
    fallback = os.environ.get("FV_TEX_FALLBACK") == "1"

    class _NoLatex(Exception):
        pass

    def compile_tex(*a, **k):
        rec.tex_compiles += 1
        if fallback:
            raise _NoLatex()
        return orig_compile(*a, **k)

    tfw.compile_tex = compile_tex
    orig_t2s_file = tm.tex_to_svg_file

    def tex_to_svg_file(*a, **k):
        try:
            return orig_t2s_file(*a, **k)
        except _NoLatex:
            # no LaTeX on this host: stand in the first cached SVG for a string the cache lacks
            rec.tex_fallbacks += 1
            tex_dir = Path(config.get_dir("tex_dir"))
            svgs = sorted(tex_dir.glob("*.svg"))
            if not svgs:
                raise
            return svgs[0]

    tm.tex_to_svg_file = tex_to_svg_file
    for owner in (manimpango, getattr(manimpango, "MarkupUtils", None)):
        if owner is not None and hasattr(owner, "text2svg"):
            orig_t2s = owner.text2svg

            def t2s(*a, _orig=orig_t2s, **k):
                rec.text_renders += 1
                return _orig(*a, **k)

            try:
                owner.text2svg = t2s
            except (AttributeError, TypeError):
                pass

    CairoRenderer.init_scene = init_scene
    CairoRenderer.render = render
    CairoRenderer.freeze_current_frame = freeze_current_frame
    CairoRenderer.update_frame = update_frame
    CairoRenderer.get_frame = get_frame
    CairoRenderer.save_static_frame_data = save_static_frame_data
    CairoRenderer.scene_finished = scene_finished
    CairoRenderer.play = play
    Scene.begin_animations = begin_animations
    Scene.add_sound = add_sound


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--script", required=True)
    ap.add_argument("--scene", required=True)
    ap.add_argument("--fps", type=int, required=True)
    ap.add_argument("--res", required=True)
    ap.add_argument("--media", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    if os.environ.get("FV_STUBS"):
        sys.path.insert(0, os.environ["FV_STUBS"])
    script = Path(a.script).resolve()
    os.chdir(script.parent)
    sys.path.insert(0, str(script.parent))
    import warnings

    warnings.simplefilter("ignore")
    import manim
    from manim import config

    assert manim.__version__ == "0.20.1", manim.__version__
    w, h = (int(x) for x in a.res.split("x"))
    config.media_dir = a.media
    config.disable_caching = True
    config.write_to_movie = False
    config.save_last_frame = False
    config.progress_bar = "none"
    config.verbosity = "ERROR"
    config.preview = False
    config.pixel_width = w
    config.pixel_height = h
    config.frame_rate = a.fps
    rec = Recorder()
    install(rec)
    out = {"fps": a.fps, "res": [w, h], "ok": False}
    t0 = time.time()
    try:
        spec = importlib.util.spec_from_file_location(script.stem, script)
        mod = importlib.util.module_from_spec(spec)
        sys.modules[script.stem] = mod
        spec.loader.exec_module(mod)
        cls = getattr(mod, a.scene)
        out["scene_base"] = manim_label(cls)
        scene = cls()
        scene.render()
        out["ok"] = True
    except BaseException as e:  # record and still write what was captured
        out["error_type"] = type(e).__name__
        out["error_detail"] = traceback.format_exc()[-4000:]  # scratch only, never published
    out["wall_s"] = time.time() - t0
    out["n_plays"] = rec.n_plays
    out["n_frozen_waits"] = rec.n_frozen_waits
    out["n_live_waits"] = rec.n_live_waits
    out["tex_compiles"] = rec.tex_compiles
    out["tex_fallbacks"] = rec.tex_fallbacks
    out["host_stubs"] = bool(os.environ.get("FV_STUBS"))
    out["text_renders"] = rec.text_renders
    out["frame_fields"] = FRAME_FIELDS
    out["frames"] = rec.frames
    out["attr"] = [[c, l, b, v[0], v[1]] for (c, l, b), v in rec.attr.items()]
    out["labels"] = sorted(rec.label_ids, key=rec.label_ids.get)
    out["frame_labels"] = rec.frame_labels
    out["geo_kinds"] = [[c, h, k, v] for (c, h, k), v in rec.geo_kinds.items()]
    out["resid_hist"] = dict(rec.resid_hist)
    out["mobject_kinds"] = dict(rec.mobject_kinds)
    Path(a.out).write_text(json.dumps(out))


if __name__ == "__main__":
    main()
