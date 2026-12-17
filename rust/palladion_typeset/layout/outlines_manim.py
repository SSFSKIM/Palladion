"""Glyph outlines against Manim's: every glyph's contours as Manim builds them from
dvisvgm's SVG (its points, their count, the contours' order, starts and directions) beside
the library's for the same LaTeX (C1 K3, the Computer Modern outlines).

usage: outlines_manim.py strings CM_GLYPHS_TSV OUT_JSON
       outlines_manim.py extract STRINGS_JSON OUT_JSON     (with Manim CE 0.20.1's Python)
       outlines_manim.py compare STRINGS_JSON MANIM_JSON --bin PLD_TYPESET_CORPUS [--rows]

`strings` writes the bodies: every probe fonts/cm-glyphs.tsv pairs a glyph by (so every
glyph the table draws), one to a body, and the constructs whose glyphs no single probe shows (matrices in each delimiter,
Manim's Matrix brackets, \big bars, radicals, S08's labels). STRINGS_JSON is a list of
MathTex bodies. `extract` builds each as `MathTex` (Manim's own
latex and dvisvgm, its template and options) and records the points of every member that
has points. `compare` typesets the same bodies with the library (`pld-typeset-corpus
items`), raises each item's outline to Manim's points as Manim's SVG import does (a line
a cubic with handles at a third and two thirds, a close a line back to the start when the
pen is elsewhere), and maps the library's em onto Manim's units by Manim's own scale
(EM) and the translation that puts the two ink boxes' centres together. Each Manim glyph
pairs with the item whose ink centre is nearest, within 0.1 em; the Manim glyphs that lie
together inside one item's ink (TeX's pieces of a stretched delimiter, which the library
draws as one item) pair with it as one, in order. A pair matches when the point counts
are equal and every point, measured from the glyph's first point, is within 1e-5 em of
Manim's: equal outlines, starts and directions. Where the first points lie apart is
layout, reported separately.
"""
import json
import subprocess
import sys

import numpy as np

TOL_EM = 1e-5
PAIR_EM = 0.1
# Manim's units per em of the library (10 pt): dvisvgm's SVG unit is the big point (10 pt
# is 9.96264 bp), one unit of Manim's SVG import; MathTex then scales by font_size / 960
# (SCALE_FACTOR_PER_FONT_POINT, at the default font size, 48).
EM = 10 * 72 / 72.27 * 48 / 960


def strings(tsv, out_path, per=1):
    """The bodies (module docstring)."""
    probes = []
    for line in open(tsv):
        if not line.startswith("#"):
            p = line.rstrip("\n").split("\t", 4)[4]
            probes.append(p[len("\\displaystyle "):] if p.startswith("\\displaystyle ") else p)
    probes = list(dict.fromkeys(probes))
    # MathTex splits its source at `{{` and `}}`; a space between the braces changes nothing
    spaced = lambda b: b.replace("{{", "{ {").replace("}}", "} }").replace("{{", "{ {").replace("}}", "} }")
    bodies = [r" \quad ".join(probes[i:i + per]) for i in range(0, len(probes), per)]
    for env in ("bmatrix", "pmatrix", "vmatrix", "Bmatrix", "Vmatrix"):
        for n in range(1, 7):
            bodies.append(rf"\begin{{{env}}} {' \\\\ '.join(['a'] * n)} \end{{{env}}}")
    for n in range(1, 9):  # Manim's Matrix brackets (mobject/matrix.py, _add_brackets)
        arr = r"\begin{array}{c}" + r"\quad \\" * n + r"\end{array}"
        for left, right in (("[", "."), (".", "]"), ("(", "."), ("\\{", "."), ("|", ".")):
            bodies.append(rf"\left{left}{arr}\right{right}")
    for r in ("x", r"\frac{a}{b}", r"\dfrac{a}{b}", r"\dfrac{\dfrac{a}{b}}{c}", r"\begin{matrix}a\\b\\c\\d\end{matrix}"):
        bodies.append(rf"\sqrt{{{r}}}")
    for b in ("big", "Big", "bigg", "Bigg"):
        bodies += [rf"\{b}l| x \{b}r|", rf"\{b}l\| x \{b}r\|"]
    bodies += [r"\tfrac{1}{2}(239)(9.0)^2 = 1.0\ \text{J}", r"\tfrac{1}{2}(211)(1.0)^2 = 148.0\ \text{J}"]
    json.dump([spaced(b) for b in bodies], open(out_path, "w"))
    print(len(probes), "probes,", len(bodies), "bodies")


def extract(strings_path, out_path):
    import tempfile

    import manim as M

    assert M.__version__ == "0.20.1", M.__version__
    bodies = json.load(open(strings_path))
    out = []
    with tempfile.TemporaryDirectory() as d, M.tempconfig(dict(media_dir=d, tex_dir=d + "/Tex", verbosity="ERROR")):
        for body in bodies:
            try:
                m = M.MathTex(body)
                out.append([x.points[:, :2].tolist() for x in m.family_members_with_points()])
            except Exception as e:  # a body Manim's LaTeX refuses
                out.append({"error": str(e)[:200]})
    json.dump(out, open(out_path, "w"))


def manim_points(verbs, points, transform):
    """Manim's points (n x 2, em) for a path of the library, placed by `transform`."""
    a, b, c, d, e, f = transform
    pts = np.array(points, dtype=float).reshape(-1, 2)
    pts = np.stack([a * pts[:, 0] + c * pts[:, 1] + e, b * pts[:, 0] + d * pts[:, 1] + f], axis=1)
    out, k, cur, start = [], 0, None, None
    for v in verbs:
        if v == 0:
            cur = start = pts[k]
            k += 1
        elif v == 1:
            out += [cur, (2 * cur + pts[k]) / 3, (cur + 2 * pts[k]) / 3, pts[k]]
            cur = pts[k]
            k += 1
        elif v == 2:
            q, p = pts[k], pts[k + 1]
            out += [cur, (cur + 2 * q) / 3, (2 * q + p) / 3, p]
            cur = p
            k += 2
        elif v == 3:
            out += [cur, pts[k], pts[k + 1], pts[k + 2]]
            cur = pts[k + 2]
            k += 3
        else:
            if np.linalg.norm(cur - start) > 1e-4 * abs(a):
                out += [cur, (2 * cur + start) / 3, (cur + 2 * start) / 3, start]
            cur = start
    return np.array(out).reshape(-1, 2)


def compare(strings_path, manim_path, tool, rows):
    bodies = json.load(open(strings_path))
    manim = json.load(open(manim_path))
    lines = "".join(json.dumps({"id": i, "tex": b}) + "\n" for i, b in enumerate(bodies))
    res = subprocess.run([tool, "items"], input=lines, capture_output=True, text=True, check=True).stdout
    ours = {r["id"]: r for r in map(json.loads, res.splitlines())}
    totals = dict(bodies=len(bodies), glyphs=0, matched=0, count_differs=0, shape_differs=0, unpaired=0,
                  manim_error=0, library_error=0)
    offsets, failures = [], []
    for i, body in enumerate(bodies):
        mg = manim[i]
        if isinstance(mg, dict):
            totals["manim_error"] += 1
            continue
        if ours.get(i, {}).get("status") != "ok":
            totals["library_error"] += 1
            continue
        items = [manim_points(it["verbs"], it["points"], it["transform"]) for it in ours[i]["all_items"] if it["verbs"]]
        items = [p for p in items if len(p)]
        mg = [np.array(g) for g in mg if g]
        if not mg or not items:
            continue
        # the similarity: Manim's scale, the translation from the ink boxes' centres
        k = EM
        centre = lambda ps: (np.min(np.concatenate(ps), axis=0) + np.max(np.concatenate(ps), axis=0)) / 2
        t = centre(mg) - k * centre(items)
        ours_c = [k * (p.min(0) + p.max(0)) / 2 + t for p in items]
        # a stretched delimiter TeX sets as several pieces is one item here (its pieces
        # top first, as Manim holds them): the Manim glyphs that lie inside an item's ink
        # (all of their points) and are not alone there are taken together, in their order
        groups, inside = [], set()
        for j, p in enumerate(items):
            lo, hi = k * p.min(0) + t - 0.02 * k, k * p.max(0) + t + 0.02 * k
            run = [n for n, g in enumerate(mg) if np.all(g >= lo) and np.all(g <= hi)]
            if len(run) > 1 and len(set(run) & inside) == 0:
                groups.append((run, j))
                inside |= set(run)
        whole = {run[0]: (np.concatenate([mg[n] for n in run]), j) for run, j in groups}
        taken = {j for _, j in groups}
        for n, g in enumerate(mg):
            if n in inside and n not in whole:
                continue
            totals["glyphs"] += 1
            if n in whole:
                g, j = whole[n]
            else:
                c = (g.min(0) + g.max(0)) / 2
                dist = [np.linalg.norm(c - oc) / k if j not in taken else np.inf for j, oc in enumerate(ours_c)]
                j = int(np.argmin(dist))
                if dist[j] > PAIR_EM:
                    totals["unpaired"] += 1
                    failures.append(dict(body=body, why="unpaired"))
                    continue
            taken.add(j)
            p = k * items[j] + t
            if len(p) != len(g):
                totals["count_differs"] += 1
                failures.append(dict(body=body, why=f"{len(g)} points in Manim, {len(p)} here"))
                continue
            err = float(np.max(np.abs((g - g[0]) - (p - p[0])))) / k
            if err > TOL_EM:
                totals["shape_differs"] += 1
                failures.append(dict(body=body, why=f"shape {err:.2e} em"))
                continue
            totals["matched"] += 1
            offsets.append(float(np.linalg.norm(g[0] - p[0])) / k)
    if offsets:
        o = np.array(offsets)
        totals["start_offset_em"] = dict(median=float(np.median(o)), p95=float(np.percentile(o, 95)), max=float(o.max()))
    print(json.dumps(totals, indent=2))
    if rows:
        for f in failures:
            print(json.dumps(f))


if __name__ == "__main__":
    if sys.argv[1] == "strings":
        strings(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "extract":
        extract(sys.argv[2], sys.argv[3])
    else:
        compare(sys.argv[2], sys.argv[3], sys.argv[sys.argv.index("--bin") + 1], "--rows" in sys.argv)
