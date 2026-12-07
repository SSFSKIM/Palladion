"""Equation layout against Manim's own LaTeX output: S2's second-registration measure,
through the production library (C1 FD13, FD15; K3 M1b and K3.b).

usage: score_manim.py SAMPLE_JSON OUT_DIR --bin PLD_TYPESET_CORPUS

SAMPLE_JSON is a drawn sample, {"population": N, "sample": [{"tex", "rep", "groups",
"pre"}]}: the strings, the owner's Tex-cache .tex path holding each (its .svg beside it is
Manim's own latex -> dvisvgm output), the byte ranges of its MathTex substrings, and the
preamble's packages. S2 drew its 200 strings into such a file; this tool never draws. The
owner's material is read where it lies, OUT_DIR must be outside the repository, and only
the printed figures (counts and rates, no strings or paths) may be committed.

Measure (S2 findings 3.3 and 3.3a): ink boxes on both sides, origin at the ink's left edge
and the first line's baseline, em = 10 pt on our side and 9.9626 bp in the SVG. The
baseline is the y of the SVG <use> of the first top-level character atom, found through
provenance; without one, both sides take the ink box's vertical centre. A string passes
when ink width and ink height are within 5% and every substring's centre is within
0.15 em of the same substring's centre in the SVG.
"""
import collections
import json
import math
import os
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

EM_BP = 10 * 72 / 72.27
TOL_SIZE, TOL_POS = 0.05, 0.15

# --- SVG ink (ported from S2's layout/compare_svg.py) -------------------------------------
TOK = re.compile(r"[MmLlHhVvCcSsQqTtZz]|-?(?:\d+\.?\d*|\.\d+)(?:e-?\d+)?")


def cubic_ext(p0, p1, p2, p3):
    vals = [p0, p3]
    a = -p0 + 3 * p1 - 3 * p2 + p3
    b = 2 * (p0 - 2 * p1 + p2)
    c = p1 - p0
    ts = []
    if abs(a) < 1e-12:
        if abs(b) > 1e-12:
            ts.append(-c / b)
    else:
        disc = b * b - 4 * a * c
        if disc >= 0:
            r = math.sqrt(disc)
            ts += [(-b + r) / (2 * a), (-b - r) / (2 * a)]
    for t in ts:
        if 0 < t < 1:
            mt = 1 - t
            vals.append(mt ** 3 * p0 + 3 * mt * mt * t * p1 + 3 * mt * t * t * p2 + t ** 3 * p3)
    return min(vals), max(vals)


def path_bbox(d):
    """Exact bounds of an SVG path's segments."""
    toks = TOK.findall(d)
    i, cmd = 0, None
    x = y = sx = sy = 0.0
    lx = ly = None
    xs, ys = [], []

    def num():
        nonlocal i
        v = float(toks[i])
        i += 1
        return v

    while i < len(toks):
        if re.match(r"[A-Za-z]", toks[i]):
            cmd = toks[i]
            i += 1
            if cmd in "Zz":
                x, y = sx, sy
                continue
        rel = cmd.islower()
        C = cmd.upper()
        ox, oy = (x, y) if rel else (0, 0)
        if C == "M":
            x, y = ox + num(), oy + num()
            sx, sy = x, y
            xs.append(x)
            ys.append(y)
            cmd = "l" if rel else "L"
        elif C == "L":
            x, y = ox + num(), oy + num()
            xs.append(x)
            ys.append(y)
        elif C == "H":
            x = ox + num()
            xs.append(x)
            ys.append(y)
        elif C == "V":
            y = oy + num()
            xs.append(x)
            ys.append(y)
        elif C in "CS":
            if C == "C":
                x1, y1 = ox + num(), oy + num()
            else:
                x1, y1 = (2 * x - lx, 2 * y - ly) if lx is not None else (x, y)
            x2, y2, x3, y3 = ox + num(), oy + num(), ox + num(), oy + num()
            a, b = cubic_ext(x, x1, x2, x3)
            xs += [a, b]
            a, b = cubic_ext(y, y1, y2, y3)
            ys += [a, b]
            lx, ly = x2, y2
            x, y = x3, y3
            continue
        elif C in "QT":
            if C == "Q":
                qx, qy = ox + num(), oy + num()
            else:
                qx, qy = (2 * x - lx, 2 * y - ly) if lx is not None else (x, y)
            x3, y3 = ox + num(), oy + num()
            c1 = (x + 2 / 3 * (qx - x), y + 2 / 3 * (qy - y))
            c2 = (x3 + 2 / 3 * (qx - x3), y3 + 2 / 3 * (qy - y3))
            a, b = cubic_ext(x, c1[0], c2[0], x3)
            xs += [a, b]
            a, b = cubic_ext(y, c1[1], c2[1], y3)
            ys += [a, b]
            lx, ly = qx, qy
            x, y = x3, y3
            continue
        lx = ly = None
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None


def svg_measure(path, hint=None):
    root = ET.parse(path).getroot()
    defs = {}
    for p in root.iter("{http://www.w3.org/2000/svg}path"):
        if p.get("id"):
            defs[p.get("id")] = path_bbox(p.get("d", ""))
    boxes = []  # (substring group id or None, x0, y0, x1, y1), SVG y down
    uses = []

    def walk(el, gid):
        tag = el.tag.split("}")[1]
        if tag == "g" and el.get("id"):
            gid = el.get("id")
        if tag == "defs":
            return
        if tag == "use":
            ref = (el.get("{http://www.w3.org/1999/xlink}href") or el.get("href") or "")[1:]
            bb = defs.get(ref)
            ux, uy = float(el.get("x", 0)), float(el.get("y", 0))
            uses.append((ref, ux, uy))
            if bb:
                boxes.append((gid, ux + bb[0], uy + bb[1], ux + bb[2], uy + bb[3]))
        elif tag == "rect":
            x0, y0 = float(el.get("x", 0)), float(el.get("y", 0))
            boxes.append((gid, x0, y0, x0 + float(el.get("width", 0)), y0 + float(el.get("height", 0))))
        elif tag == "path" and not el.get("id"):
            bb = path_bbox(el.get("d", ""))
            if bb:
                boxes.append((gid, *bb))
        for c in el:
            walk(c, gid)

    walk(root, None)
    if not boxes:
        return None
    # dvisvgm names glyphs g<font>-<code>; the hint is (code, occurrence in x order).
    base, how = None, "fallback-centre"
    if hint:
        code, occ = hint
        cand = sorted((u for u in uses if u[0].endswith("-%d" % code)), key=lambda u: u[1])
        if len(cand) > occ:
            base, how = cand[occ][2], "glyph"
    x0 = min(b[1] for b in boxes)
    y0 = min(b[2] for b in boxes)
    x1 = max(b[3] for b in boxes)
    y1 = max(b[4] for b in boxes)
    groups = {}
    for g, a, b, c, d in boxes:
        if g is None:
            continue
        G = groups.setdefault(g, [1e9, 1e9, -1e9, -1e9])
        G[0], G[1], G[2], G[3] = min(G[0], a), min(G[1], b), max(G[2], c), max(G[3], d)
    if base is None:
        base = (y0 + y1) / 2
    em = lambda v: v / EM_BP
    cent = {g: (em((v[0] + v[2]) / 2 - x0), em(base - (v[1] + v[3]) / 2)) for g, v in groups.items()}
    return {"w": em(x1 - x0), "h": em(y1 - y0), "groups": cent, "base_how": how}


# --- our side ---------------------------------------------------------------------------
def ascii_code(ch):
    """The character code dvisvgm gives the glyph a character atom draws in Computer
    Modern (cmmi10 letters, cmr10 digits and punctuation keep their ASCII codes)."""
    if not ch or len(ch) != 1:
        return None
    if ch.isascii() and (ch.isalnum() or ch in "=+()[]<>/;!?.,:'"):
        return ord(ch)
    return None


def terms(syntax):
    """Top-level terms (S2's first registration, 3.3a): the root's children, with a text
    run split into its characters, each an atom in TeX. Rows are (parent, start, end, kind)
    in pre-order; node 0 is the root."""
    children = collections.defaultdict(list)
    for k, (parent, *_rest) in enumerate(syntax):
        children[parent].append(k)

    def chars(k):
        for c in children[k]:
            if syntax[c][3] == "Char":
                yield c
            else:
                yield from chars(c)

    out = []
    for k in children[0]:
        kind = syntax[k][3]
        if kind in ("ItemText", "TokenWord") and any(True for _ in chars(k)):
            out += [(syntax[c][1], syntax[c][2], "Char") for c in chars(k)]
        else:
            out.append((syntax[k][1], syntax[k][2], kind))
    return out


def baseline_hint(r):
    """(code, occurrence) of the glyph of the first top-level character atom."""
    glyphs = [i for i in r["items"] if not i["rule"] and i["s0"] is not None]
    for a, b, kind in terms(r["syntax"]):
        if kind != "Char":
            continue
        g = [i for i in glyphs if a <= i["s0"] < b]
        if len(g) != 1 or ascii_code(g[0]["text"]) is None:
            continue
        code = ascii_code(g[0]["text"])
        same = sorted((i for i in glyphs if ascii_code(i["text"]) == code), key=lambda i: i["x"])
        return code, same.index(g[0])
    return None


def our_measure(r, groups, centre):
    items = r["items"]
    if not items:
        return None
    x0 = min(i["ink"][0] for i in items)
    x1 = max(i["ink"][2] for i in items)
    y0 = min(i["ink"][1] for i in items)
    y1 = max(i["ink"][3] for i in items)
    yb = (y0 + y1) / 2 if centre else 0.0
    cent = {}
    for gid, a, b in groups:
        sel = [i for i in items if i["s0"] is not None and a <= i["s0"] < b]
        if sel:
            gx0 = min(i["ink"][0] for i in sel)
            gx1 = max(i["ink"][2] for i in sel)
            gy0 = min(i["ink"][1] for i in sel)
            gy1 = max(i["ink"][3] for i in sel)
            cent[gid] = ((gx0 + gx1) / 2 - x0, (gy0 + gy1) / 2 - yb)
    return {"w": x1 - x0, "h": y1 - y0, "groups": cent}


def score(sample, ours):
    rows = []
    for k, s in enumerate(sample):
        t = ours[k]
        rec = {"k": k, "n_groups": len(s["groups"]), "pre": s["pre"], "multiline": "\\\\" in s["tex"]}
        if t["status"] != "ok":
            rec["status"] = "ours-failed:" + t["status"]
            rows.append(rec)
            continue
        hint = baseline_hint(t)
        svg = os.path.realpath(s["rep"])[:-4] + ".svg"
        sv = svg_measure(svg, hint)
        tm = our_measure(t, s["groups"], centre=(not sv or sv["base_how"] != "glyph"))
        rec["base_how"] = sv["base_how"] if sv else None
        if not sv or not tm:
            rec["status"] = "unmeasurable"
            rows.append(rec)
            continue
        dw = abs(tm["w"] - sv["w"]) / sv["w"] if sv["w"] else 0.0
        dh = abs(tm["h"] - sv["h"]) / sv["h"] if sv["h"] else 0.0
        worst, missing = 0.0, []
        for g in sorted(set(sv["groups"]) | set(tm["groups"])):
            if g not in sv["groups"] or g not in tm["groups"]:
                missing.append(g)
                continue
            a, b = sv["groups"][g], tm["groups"][g]
            worst = max(worst, math.hypot(a[0] - b[0], a[1] - b[1]))
        reasons = [n for n, bad in (("width", dw > TOL_SIZE), ("height", dh > TOL_SIZE),
                                    ("group-position", worst > TOL_POS), ("group-missing", bool(missing))) if bad]
        rec.update(status="scored", dw=dw, dh=dh, worst_em=worst, missing=missing, reasons=reasons,
                   passed=not reasons, fonts=sorted({i["font"] for i in t["items"] if i["font"]}))
        rows.append(rec)
    return rows


def summarize(population, rows):
    sc = [r for r in rows if r["status"] == "scored"]
    return {
        "population": population,
        "n": len(rows),
        "scored": len(sc),
        "pass": sum(r["passed"] for r in sc),
        "rate": sum(r["passed"] for r in sc) / len(sc) if sc else None,
        "fail_reasons": dict(collections.Counter(x for r in sc for x in r["reasons"])),
        "failed_strings_by_reasons": dict(collections.Counter("+".join(r["reasons"]) for r in sc if r["reasons"])),
        "not_scored": dict(collections.Counter(r["status"] for r in rows if r["status"] != "scored")),
        "multi_group": sum(1 for r in sc if r["n_groups"] > 1),
        "multi_group_pass": sum(1 for r in sc if r["n_groups"] > 1 and r["passed"]),
        "baseline_from_glyph": sum(1 for r in sc if r.get("base_how") == "glyph"),
        "nonstandard_preamble": sum(1 for r in sc if set(r["pre"]) - {"english", "babel", "amsmath", "amssymb"}),
        "fonts_drawn": dict(collections.Counter(f for r in sc for f in r["fonts"])),
    }


def inside_repository(path):
    here = os.path.dirname(os.path.abspath(__file__))
    top = subprocess.run(["git", "-C", here, "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
    p = os.path.realpath(path)
    return bool(top) and (p == os.path.realpath(top) or p.startswith(os.path.realpath(top) + os.sep))


def main():
    args = sys.argv[1:]
    if len(args) != 4 or args[2] != "--bin":
        sys.exit(__doc__)
    sample_path, out_dir, binary = args[0], args[1], args[3]
    if inside_repository(out_dir):
        sys.exit(f"{out_dir} is inside the repository; the results name owner material and stay outside it")
    os.makedirs(out_dir, exist_ok=True)
    S = json.load(open(sample_path))
    sample = S["sample"]
    lines = "".join(json.dumps({"id": k, "tex": s["tex"]}) + "\n" for k, s in enumerate(sample))
    run = subprocess.run([binary, "items"], input=lines, capture_output=True, text=True, check=True)
    ours = [json.loads(l) for l in run.stdout.splitlines()]
    assert len(ours) == len(sample) and all(o["id"] == k for k, o in enumerate(ours))
    rows = score(sample, ours)
    with open(os.path.join(out_dir, "scores.jsonl"), "w") as f:
        for r in rows:
            f.write(json.dumps(r) + "\n")
    summ = summarize(S["population"], rows)
    with open(os.path.join(out_dir, "summary.json"), "w") as f:
        json.dump(summ, f, indent=1)
    print(json.dumps(summ, indent=1))


if __name__ == "__main__":
    main()
