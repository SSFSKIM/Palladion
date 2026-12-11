#!/usr/bin/env python3
"""Aggregate dryrun.py outputs over the sample into the tables of change-classes.md.

    python3 aggregate.py <scratch dir> [--from 0 --to 60] [--ref <reference root>]

With --ref, each scene's captured frame count is checked against its rendered video's frame
count (ffprobe). Prints Markdown; nothing here reads or prints a name from the reference set.
"""
from __future__ import annotations

import argparse
import glob
import json
import subprocess
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np

CLS3 = ("translate", "similarity", "affine")

# Palladion mechanism each Manim label maps to (labels are Manim's own class names)
TRIM = {"Create", "Uncreate", "Write", "Unwrite", "DrawBorderThenFill", "ShowPartial",
        "ShowPassingFlash", "ShowPassingFlashWithThinningStrokeWidth", "ShowIncreasingSubsets",
        "ShowSubmobjectsOneByOne", "AddTextLetterByLetter", "RemoveTextLetterByLetter",
        "AddTextWordByWord", "TypeWithCursor", "UntypeWithCursor", "SpiralIn", "Circumscribe",
        "ShowCreationThenFadeOut", "ApplyWave"}
MORPH = {"Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
         "CounterclockwiseTransform", "MoveToTarget", ".animate", "ApplyMethod", "ApplyFunction",
         "ApplyMatrix", "ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter",
         "ApplyComplexFunction", "Homotopy", "SmoothedVectorizedHomotopy", "ComplexHomotopy",
         "PhaseFlow", "CyclicReplace", "Swap", "FadeTransform", "FadeTransformPieces",
         "TransformMatchingShapes", "TransformMatchingTex", "TransformMatchingAbstractBase",
         "Restore", "ScaleInPlace", "ShrinkToCenter", "FadeToColor", "FadeIn", "FadeOut",
         "GrowFromCenter", "GrowFromPoint", "GrowFromEdge", "GrowArrow", "SpinInFromNothing",
         "Indicate", "FocusOn", "Flash", "Wiggle", "Rotate", "Rotating", "MoveAlongPath",
         "TracedPath", "Broadcast", "ChangeDecimalToValue", "ChangeSpeed"}


def mech(label: str) -> str:
    lab = label.split(":", 1)[1] if label.startswith("finish:") else label
    base = lab.rstrip("*")
    if lab.startswith("updater:"):
        return "regeneration/updater"
    if base in TRIM:
        return "trim-like (partial drawing)"
    if base in MORPH:
        return "morph/transform-like"
    if lab in ("between-plays", "other"):
        return "outside animations (code between plays, other objects' updaters)"
    if base in ("UpdateFromFunc", "UpdateFromAlphaFunc", "MaintainPositionRelativeTo"):
        return "regeneration/updater"
    return "other animation"


def pct(a, b):
    return f"{100.0 * a / b:.1f}%" if b else "n/a"


def wq(values, weights, qs):
    """weighted quantiles (values repeated by weights)."""
    v = np.asarray(values, float)
    w = np.asarray(weights, float)
    if not len(v):
        return [float("nan")] * len(qs)
    o = np.argsort(v)
    v, w = v[o], w[o]
    c = np.cumsum(w)
    tot = c[-1]
    return [float(v[np.searchsorted(c, q * tot - 1e-9)]) if q < 1 else float(v[-1]) for q in qs]


def video_frames(ref: Path, item) -> int | None:
    w, h = item["res"]
    q = f"{h}p{item['fps']}"
    vids = glob.glob(str(ref / item["entry"] / "source" / "**" / "videos" / "*" / q / (item["scene"] + ".mp4")),
                     recursive=True)
    best = None
    for v in vids:
        r = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-count_packets",
                            "-show_entries", "stream=nb_read_packets", "-of", "csv=p=0", v],
                           capture_output=True, text=True).stdout.strip()
        try:
            n = int(r.split(",")[0])
        except ValueError:
            continue
        best = n if best is None else best
        if best != n:
            best = ("ambiguous", best, n)
    return best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("scratch")
    ap.add_argument("--from", dest="lo", type=int, default=0)
    ap.add_argument("--to", dest="hi", type=int, default=60)
    ap.add_argument("--ref")
    a = ap.parse_args()
    scratch = Path(a.scratch)
    order = json.loads((scratch / "sample.json").read_text())["order"][a.lo:a.hi]
    P = print

    rows = []  # pooled per-frame rows: dict of fields
    frame_mechs = []  # per pooled row: set of Palladion mechanisms among its new/class-4/class-5 draws
    attr = defaultdict(lambda: [0, 0])  # (class, label) -> [draw-frames, points]
    attr_b = defaultdict(lambda: [0, 0])  # boundary only
    resid = Counter()
    failures = Counter()
    partial = 0
    per_scene = []
    base_counts = Counter()
    tex_miss = text_miss = 0
    fc_check = Counter()
    fc_detail = []
    kinds = Counter()
    geo_kinds = Counter()
    for item in order:
        f = scratch / "out" / f"{item['idx']}.json"
        if not f.exists():
            failures["not run"] += 1
            continue
        d = json.loads(f.read_text())
        frames = d.get("frames", [])
        if not d.get("ok"):
            failures[d.get("error_type", "?")] += 1
            if frames:
                partial += 1
            per_scene.append((item["idx"], d, None))
            continue
        F = d["frame_fields"]
        idx = {k: i for i, k in enumerate(F)}
        base_counts[d.get("scene_base", "?")] += 1
        tex_miss += d.get("tex_compiles", 0)
        text_miss += d.get("text_renders", 0)
        labs = d.get("labels", [])
        for fr, fl in zip(frames, d.get("frame_labels", [[]] * len(frames))):
            rows.append(fr)
            frame_mechs.append(frozenset(mech(labs[i]) for i in fl))
        for c, l, b, n, p in d["attr"]:
            attr[(c, l)][0] += n
            attr[(c, l)][1] += p
            if b:
                attr_b[(c, l)][0] += n
                attr_b[(c, l)][1] += p
        kinds.update(d.get("mobject_kinds", {}))
        for c, h, k, v in d.get("geo_kinds", []):
            geo_kinds[(c, h, k)] += v
        for k, v in d.get("resid_hist", {}).items():
            resid[int(k)] += v
        nfr = sum(fr[idx["rep"]] for fr in frames)
        if a.ref:
            vf = video_frames(Path(a.ref), item)
            if vf is None:
                fc_check["no video found"] += 1
            elif isinstance(vf, tuple):
                fc_check["several videos disagree"] += 1
            elif vf == nfr:
                fc_check["equal"] += 1
            else:
                fc_check["differs"] += 1
                fc_detail.append((item["idx"], nfr, vf))
        per_scene.append((item["idx"], d, idx))

    F = None
    for _, d, idx in per_scene:
        if idx:
            F = d["frame_fields"]
            break
    I = {k: i for i, k in enumerate(F)}
    R = np.array(rows, dtype=np.int64)
    rep = R[:, I["rep"]]
    draws = R[:, I["draws"]]
    nframes = int(rep.sum())
    ok_scenes = sum(1 for _, d, idx in per_scene if idx)
    P(f"## Sample run\n")
    P(f"- scenes drawn: {len(order)}; ran to completion: {ok_scenes}; failed: {sum(failures.values())} "
      f"({dict(failures)}; {partial} of them with partial frames, not pooled)")
    P(f"- scene base classes (Manim's, '*' = script subclass): {dict(base_counts)}")
    P(f"- frames pooled: {nframes} ({nframes / 30 / 60:.1f} min at 30 fps)")
    P(f"- Tex compiles needed (cache misses): {tex_miss}; Pango text renders (cache misses): {text_miss}")
    if a.ref:
        P(f"- captured frame count vs the rendered video's: {dict(fc_check)} {fc_detail[:10]}")
    P("")

    def dist(vals, w, label):
        q = wq(vals, w, [0.5, 0.9, 0.99, 1.0])
        mean = float((np.asarray(vals) * w).sum() / w.sum()) if w.sum() else float("nan")
        P(f"| {label} | {int(w.sum())} | {mean:.1f} | {q[0]:.0f} | {q[1]:.0f} | {q[2]:.0f} | {q[3]:.0f} |")

    P("## Draws per frame (drawn VMobjects)\n")
    P("| frames | n | mean | median | p90 | p99 | max |\n|---|---|---|---|---|---|---|")
    dist(draws, rep, "all frames")
    st32 = R[:, I["static32"]] == 1
    dist(draws[~st32], rep[~st32], "frames that differ from the previous (float32)")
    # per-scene medians
    med = []
    for _, d, idx in per_scene:
        if not idx:
            continue
        fr = np.array(d["frames"], dtype=np.int64)
        if len(fr):
            med.append(wq(fr[:, idx["draws"]], fr[:, idx["rep"]], [0.5, 1.0]))
    med = np.array(med)
    P(f"\nPer scene: median of per-scene median draws {np.median(med[:, 0]):.0f}, "
      f"range of per-scene medians {med[:, 0].min():.0f}–{med[:, 0].max():.0f}; "
      f"per-scene max draws: median {np.median(med[:, 1]):.0f}, max {med[:, 1].max():.0f}\n")

    tk = sum(kinds.values())
    P("Drawn VMobjects by Manim class (share of draw-frames; '*' = a script subclass of it): " + ", ".join(
        f"{k} {pct(v, tk)}" for k, v in kinds.most_common(12)) + "\n")

    P("## Change classes\n")
    classes = [("new", ["new"]), ("1 unchanged", ["unchanged"]), ("2 style only", ["style"]),
               ("3 affine (all)", list(CLS3)), ("3a translate", ["translate"]),
               ("3b similarity (rotate/uniform scale)", ["similarity"]), ("3c general affine", ["affine"]),
               ("4 non-affine, same count", ["nonaffine"]), ("5 point count changed", ["count"])]
    tot_df = int((draws * rep).sum())
    P(f"Draw-frames (drawn VMobject x frame): {tot_df}\n")
    P("| class | share of draw-frames | share of all frames with >=1 | share of changing frames with >=1 |\n|---|---|---|---|")
    chg = ~st32
    for name, cols in classes:
        cnt = sum(R[:, I[c]] for c in cols)
        df = int((cnt * rep).sum())
        fr_with = int(rep[cnt > 0].sum())
        fr_with_chg = int(rep[(cnt > 0) & chg].sum())
        P(f"| {name} | {pct(df, tot_df)} | {pct(fr_with, nframes)} | {pct(fr_with_chg, int(rep[chg].sum()))} |")
    geomchg = (R[:, I["nonaffine"]] + R[:, I["count"]] + R[:, I["new"]]) > 0
    P(f"\nFrames with >=1 draw needing new geometry (class 4, 5 or new): {pct(int(rep[geomchg].sum()), nframes)} of all frames, "
      f"{pct(int(rep[geomchg & chg].sum()), int(rep[chg].sum()))} of changing frames.")
    c45 = (R[:, I["nonaffine"]] + R[:, I["count"]])
    P(f"Within a frame that has class 4/5 draws: share of that frame's draws in class 4/5: "
      f"median {wq(c45[c45 > 0] / np.maximum(draws[c45 > 0], 1), rep[c45 > 0], [0.5])[0] * 100:.1f}%, "
      f"p90 {wq(c45[c45 > 0] / np.maximum(draws[c45 > 0], 1), rep[c45 > 0], [0.9])[0] * 100:.1f}%\n")

    P("## Static and paint-only frames\n")
    for k, lab in (("static64", "bit-identical (float64)"), ("static32", "identical in float32"),
                   ("static_tol", "unchanged within tolerance (1e-9 relative points, 1e-9 paint)")):
        P(f"- fully static, {lab}: {pct(int(rep[R[:, I[k]] == 1].sum()), nframes)}")
    wait = R[:, I["is_wait"]] == 1
    P(f"- frames inside `wait`s: {pct(int(rep[wait].sum()), nframes)}; static frames that are not in a wait: "
      f"{pct(int(rep[st32 & ~wait].sum()), nframes)}; wait frames that change (updaters): {pct(int(rep[~st32 & wait].sum()), nframes)}")
    P(f"- frames where the camera changed: {pct(int(rep[R[:, I['cam_changed']] == 1].sum()), nframes)}")
    nchg = int(rep[chg].sum())
    po = R[:, I["paint_only"]] == 1
    poc = R[:, I["paint_only_comp"]] == 1
    P(f"- of the {nchg} frames that differ from their predecessor (float32): paint-only (draw list, points and "
      f"stroke widths identical in float32): {pct(int(rep[po].sum()), nchg)}; also with every paint's visibility "
      f"(fill/stroke/background alpha zero or not) unchanged: {pct(int(rep[poc].sum()), nchg)}")
    aff_only = chg & ((R[:, I["nonaffine"]] + R[:, I["count"]] + R[:, I["new"]]) == 0) & (R[:, I["disappeared"]] == 0)
    P(f"- of those changing frames, every drawn VMobject is unchanged, style-only or affine, none new and none "
      f"leaving: {pct(int(rep[aff_only].sum()), nchg)}\n")

    P("## Classes 4, 5 and new, by driving animation\n")
    for cls in ("nonaffine", "count", "new"):
        items = [(l, v) for (c, l), v in attr.items() if c == cls]
        tot = sum(v[0] for _, v in items)
        totp = sum(v[1] for _, v in items)
        P(f"### {cls}: {tot} draw-frames, {totp} points\n")
        P("| driver | draw-frames | share | points | of which at a play's first frame |\n|---|---|---|---|---|")
        agg = defaultdict(lambda: [0, 0, 0])
        for l, v in items:
            key = l.split(":", 1)[1] if l.startswith("finish:") else l
            agg[key][0] += v[0]
            agg[key][1] += v[1]
            agg[key][2] += attr_b.get((cls, l), [0, 0])[0]
        for l, v in sorted(agg.items(), key=lambda kv: -kv[1][0]):
            if v[0] / max(tot, 1) < 0.002:
                continue
            P(f"| {l} | {v[0]} | {pct(v[0], tot)} | {v[1]} | {pct(v[2], v[0])} |")
        rest = [v for l, v in agg.items() if v[0] / max(tot, 1) < 0.002]
        if rest:
            P(f"| ({len(rest)} others under 0.2% each) | {sum(v[0] for v in rest)} | {pct(sum(v[0] for v in rest), tot)} | {sum(v[1] for v in rest)} | |")
        P("")
        mm = defaultdict(lambda: [0, 0])
        for l, v in items:
            mm[mech(l)][0] += v[0]
            mm[mech(l)][1] += v[1]
        P("| Palladion mechanism | draw-frames | share | points share |\n|---|---|---|---|")
        for k, v in sorted(mm.items(), key=lambda kv: -kv[1][0]):
            P(f"| {k} | {v[0]} | {pct(v[0], tot)} | {pct(v[1], totp)} |")
        P("")

    P("### Manim class of the geometry-changing draws, by driver kind (draw-frames)\n")
    for cls in ("new", "nonaffine", "count"):
        for h in ("updater", "animation", "outside"):
            sub = Counter({k: v for (c, hh, k), v in geo_kinds.items() if c == cls and hh == h})
            t = sum(sub.values())
            if t:
                P(f"- {cls} / {h} ({t}): " + ", ".join(f"{k} {pct(v, t)}" for k, v in sub.most_common(6)))
    P("")
    P("### Frames by the mechanisms their new/class-4/class-5 draws need\n")
    P("A frame counts under every mechanism one of its geometry-changing draws maps to.\n")
    P("| mechanism | share of all frames | share of changing frames |\n|---|---|---|")
    mc = Counter()
    for fm, r_ in zip(frame_mechs, rep):
        for m_ in fm:
            mc[m_] += int(r_)
    for k, v in mc.most_common():
        P(f"| {k} | {pct(v, nframes)} | {pct(v, nchg)} |")
    regen = {"regeneration/updater", "outside animations (code between plays, other objects' updaters)", "other animation"}
    only_tm = sum(int(r_) for fm, r_ in zip(frame_mechs, rep) if fm and not (fm & regen))
    any_regen = sum(int(r_) for fm, r_ in zip(frame_mechs, rep) if fm & regen)
    P(f"\nFrames whose geometry changes are all trim-like or morph-like: {pct(only_tm, nframes)} of all frames; "
      f"frames with at least one draw regenerated by an updater, by code outside animations or by another "
      f"animation: {pct(any_regen, nframes)}\n")

    P("## Points per frame in the geometry-changing classes\n")
    P("Manim points (4 per cubic Bezier segment, 3 coordinates each).\n")
    P("| quantity | over | mean | median | p90 | p99 | max |\n|---|---|---|---|---|---|---|")
    for name, col in (("class 4 points", ["pts_nonaffine"]), ("class 5 points", ["pts_count"]),
                      ("class 4+5 points", ["pts_nonaffine", "pts_count"]),
                      ("class 4+5+new points", ["pts_nonaffine", "pts_count", "pts_new"])):
        v = sum(R[:, I[c]] for c in col)
        for over, m in (("all frames", np.ones(len(v), bool)), ("frames with any", v > 0)):
            if not m.any():
                continue
            q = wq(v[m], rep[m], [0.5, 0.9, 0.99, 1.0])
            mean = float((v[m] * rep[m]).sum() / rep[m].sum())
            P(f"| {name} | {over} | {mean:.0f} | {q[0]:.0f} | {q[1]:.0f} | {q[2]:.0f} | {q[3]:.0f} |")
    v45 = R[:, I["nonaffine"]] + R[:, I["count"]]
    q = wq(v45, rep, [0.5, 0.9, 0.99, 1.0])
    P(f"\nDraws in class 4+5 per frame: median {q[0]:.0f}, p90 {q[1]:.0f}, p99 {q[2]:.0f}, max {q[3]:.0f}; "
      f"over frames with any: {wq(v45[v45 > 0], rep[v45 > 0], [0.5, 0.9, 1.0])}\n")

    P("## Affine fit residuals (max residual / object size, same-count point changes, non-translation)\n")
    P("| log10 bucket | count |\n|---|---|")
    for k in sorted(resid):
        P(f"| {k} | {resid[k]} |")
    P(f"\nNoise-level changes (below tolerance) counted as unchanged: {int((R[:, I['noise']] * rep).sum())} draw-frames\n")

    P("## Why a changing frame is not paint-only\n")
    P("Frames that differ from their predecessor (float32) and are not paint-only, by cause. Causes, in the "
      "order used for the first-cause attribution: morph (a class 4/5 draw driven by a Transform-family or "
      "other morph-like animation), camera (the camera's frame or angles moved), regeneration (a new or "
      "class 4/5 draw driven by an updater, always_redraw, or code outside animations), trim (a new or class "
      "4/5 draw driven by Create/Write-style partial drawing), moving transform (a class-3 affine draw), new "
      "or removed draw (a draw joining or leaving the list, not already explained), other (the rest: a "
      "stroke width or per-paint visibility change with no geometry change, an animation not in the maps).\n")
    order_c = ["morph", "camera", "regeneration", "trim", "moving transform", "new or removed draw", "other"]
    MAP = {"morph/transform-like": "morph", "regeneration/updater": "regeneration",
           "outside animations (code between plays, other objects' updaters)": "regeneration",
           "trim-like (partial drawing)": "trim", "other animation": "other"}

    def causes(row, fm):
        c = set()
        for m_ in fm:
            c.add(MAP.get(m_, "other"))
        if row[I["cam_changed"]]:
            c.add("camera")
        if row[I["translate"]] + row[I["similarity"]] + row[I["affine"]] > 0:
            c.add("moving transform")
        if row[I["new"]] > 0 or row[I["disappeared"]] > 0:
            c.add("new or removed draw")
        if not c:
            c.add("other")
        return c

    def split(rows_, fms_):
        allc, first = Counter(), Counter()
        tot = 0
        for row, fm in zip(rows_, fms_):
            if row[I["static32"]] or row[I["paint_only"]]:
                continue
            r_ = int(row[I["rep"]])
            tot += r_
            c = causes(row, fm)
            for k in c:
                allc[k] += r_
            first[next(k for k in order_c if k in c)] += r_
        return tot, allc, first

    tot_np, allc, first = split(R, frame_mechs)
    P(f"Pooled: {tot_np} frames ({pct(tot_np, nframes)} of all frames, {pct(tot_np, nchg)} of changing frames).\n")
    P("| cause | first cause (share) | any cause (share; a frame counts under each) |\n|---|---|---|")
    for k in order_c:
        P(f"| {k} | {pct(first[k], tot_np)} | {pct(allc[k], tot_np)} |")
    P("\nPer scene, first cause (share of that scene's changing, non-paint-only frames):\n")
    P("| idx | frames | " + " | ".join(order_c) + " |\n|" + "---|" * (len(order_c) + 2))
    off = 0
    for i_, d, idx in per_scene:
        if not idx:
            continue
        n_ = len(d["frames"])
        t_, _, f_ = split(R[off:off + n_], frame_mechs[off:off + n_])
        off += n_
        P(f"| {i_} | {t_} | " + " | ".join(pct(f_[k], t_) for k in order_c) + " |")
    P("")

    P("## Robustness over scenes (the sampling unit)\n")
    P("Pooled share, its 95% bootstrap interval (2000 resamples of scenes, seed 1), and the per-scene median "
      "and interquartile range.\n")
    P("| metric | pooled | bootstrap 95% | per-scene median | per-scene IQR | scenes with any |\n|---|---|---|---|---|---|")
    regen_set = {"regeneration/updater", "outside animations (code between plays, other objects' updaters)", "other animation"}
    sc_rows = []  # per scene: dict metric -> (numerator, denominator)
    off = 0
    for _, d, idx in per_scene:
        if not idx:
            continue
        n_ = len(d["frames"])
        fr = R[off:off + n_]
        fm = frame_mechs[off:off + n_]
        off += n_
        r_ = fr[:, I["rep"]]
        tot = int(r_.sum())
        st = fr[:, I["static32"]] == 1
        chg_ = int(r_[~st].sum())
        g45 = (fr[:, I["nonaffine"]] + fr[:, I["count"]]) > 0
        gn = fr[:, I["new"]] > 0
        rg = np.array([bool(x & regen_set) for x in fm])
        tm = np.array([bool(x) and not (x & regen_set) for x in fm])
        dfr = int((fr[:, I["draws"]] * r_).sum())
        c45d = int(((fr[:, I["nonaffine"]] + fr[:, I["count"]] + fr[:, I["new"]]) * r_).sum())
        c3d = int(((fr[:, I["translate"]] + fr[:, I["similarity"]] + fr[:, I["affine"]]) * r_).sum())
        c2d = int((fr[:, I["style"]] * r_).sum())
        sc_rows.append({
            "fully static frames": (int(r_[st].sum()), tot),
            "frames with a class 4/5 draw": (int(r_[g45].sum()), tot),
            "frames with a new draw": (int(r_[gn].sum()), tot),
            "frames with regenerated geometry (updater/outside)": (int(r_[rg].sum()), tot),
            "frames whose geometry changes are all trim/morph": (int(r_[tm].sum()), tot),
            "paint-only frames, of changing frames": (int(r_[fr[:, I["paint_only"]] == 1].sum()), chg_),
            "draw-frames in class 4/5/new": (c45d, dfr),
            "draw-frames in class 3 (affine)": (c3d, dfr),
            "draw-frames in class 2 (style)": (c2d, dfr),
        })
    rng = np.random.default_rng(1)
    for key in sc_rows[0]:
        num = np.array([r[key][0] for r in sc_rows], float)
        den = np.array([r[key][1] for r in sc_rows], float)
        pooled = num.sum() / den.sum()
        bs = []
        for _ in range(2000):
            k = rng.integers(0, len(num), len(num))
            bs.append(num[k].sum() / max(den[k].sum(), 1))
        lo, hi = np.percentile(bs, [2.5, 97.5])
        per = num[den > 0] / den[den > 0]
        q1, q2, q3 = np.percentile(per, [25, 50, 75])
        if not len(num):
            continue
        P(f"| {key} | {pooled * 100:.1f}% | {lo * 100:.1f}–{hi * 100:.1f}% | {q2 * 100:.1f}% | {q1 * 100:.1f}–{q3 * 100:.1f}% | "
          f"{int((num > 0).sum())}/{len(num)} |")
    P("")

    P("## Per scene (opaque index; counts only)\n")
    P("| idx | fps | frames | median draws | max draws | static (f32) | frames w/ class 4/5 | frames w/ new | paint-only of changing |\n|---|---|---|---|---|---|---|---|---|")
    for i, d, idx in per_scene:
        if not idx:
            P(f"| {i} | {d.get('fps', '')} | failed: {d.get('error_type')} | | | | | | |")
            continue
        fr = np.array(d["frames"], dtype=np.int64)
        if not len(fr):
            P(f"| {i} | {d['fps']} | 0 | | | | | | |")
            continue
        r = fr[:, idx["rep"]]
        n = int(r.sum())
        dr = fr[:, idx["draws"]]
        s = fr[:, idx["static32"]] == 1
        g = (fr[:, idx["nonaffine"]] + fr[:, idx["count"]]) > 0
        nw = fr[:, idx["new"]] > 0
        po_ = fr[:, idx["paint_only"]] == 1
        q = wq(dr, r, [0.5, 1.0])
        P(f"| {i} | {d['fps']} | {n} | {q[0]:.0f} | {q[1]:.0f} | {pct(int(r[s].sum()), n)} | {pct(int(r[g].sum()), n)} | "
          f"{pct(int(r[nw].sum()), n)} | {pct(int(r[po_].sum()), int(r[~s].sum()))} |")


if __name__ == "__main__":
    main()
