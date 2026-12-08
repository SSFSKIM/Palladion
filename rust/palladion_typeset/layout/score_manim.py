"""Equation layout against Manim's own LaTeX output: S2's second-registration measure,
through the production library (C1 FD13, FD15; K3 M1b and K3.b).

usage: score_manim.py SAMPLE_JSON --bin PLD_TYPESET_CORPUS [--rows]

SAMPLE_JSON is a drawn sample, {"population": N, "sample": [{"tex", "rep", "groups",
"pre"}]}: the strings, the owner's Tex-cache .tex path holding each (its .svg beside it is
Manim's own latex -> dvisvgm output), the byte ranges of its MathTex substrings, and the
preamble's packages. S2 drew its 200 strings into such a file; this tool never draws.

The owner's material is read where it lies. The tool prints aggregate figures (counts and
rates, no strings or paths), the only output that may be committed. With --rows it also
writes per-string results into a fresh private run directory it creates under
~/.local/share/palladion-k3/; no output path is accepted. Without the sample, or without
any of the references it names, the tool says so on stderr and exits with SKIPPED (77).

Measure (S2 findings 3.3 and 3.3a): ink boxes on both sides from curve extrema, origin
at the ink's left edge and the first line's baseline, em = 10 pt on our side and
9.9626 bp in the SVG. The baseline is the y of the SVG <use> of the first top-level
character atom, found through provenance; without one, both sides take the ink box's
vertical centre. A string passes when ink width and ink height are within 5% and every
substring's centre is within 0.15 em of the same substring's centre in the SVG.

The rate is over every drawn string (FD15: 90% of 200): a string the library fails to
typeset counts as a failure, by its error class. A reference that is missing or holds
geometry this reader does not bound (transforms, arcs, styles, other elements) aborts
the run instead of producing a score.
"""
import collections
import json
import math
import os
import re
import subprocess
import sys
import time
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


class BrokenReference(Exception):
    """A reference SVG is missing or holds geometry this reader does not bound."""


# What dvisvgm writes for these references, and all this reader bounds: anything else
# (a transform, a stroke, a style, another element) would move ink it does not see.
SVG_ALLOWED = {
    "svg": {"width", "height", "viewBox", "version"},
    "defs": set(),
    "g": {"id"},
    "path": {"d", "id"},
    "use": {"href", "x", "y"},
    "rect": {"x", "y", "width", "height"},
}


def check_svg(root, path):
    for el in root.iter():
        tag = el.tag.split("}")[-1]
        if tag not in SVG_ALLOWED:
            raise BrokenReference(f"{path}: unsupported element <{tag}>")
        extra = {a.split("}")[-1] for a in el.attrib} - SVG_ALLOWED[tag]
        if extra:
            raise BrokenReference(f"{path}: unsupported attribute(s) {sorted(extra)} on <{tag}>")
        if tag == "path":
            bad = set(re.findall(r"[A-Za-z]", el.get("d", ""))) - set("MmLlHhVvCcSsQqTtZz")
            if bad:
                raise BrokenReference(f"{path}: unsupported path command(s) {sorted(bad)}")


def svg_measure(path, hint=None):
    if not os.path.isfile(path):
        raise BrokenReference(f"{path}: missing")
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as e:
        raise BrokenReference(f"{path}: {e}") from e
    check_svg(root, path)
    defs = {}
    for p in root.iter("{http://www.w3.org/2000/svg}path"):
        if p.get("id"):
            defs[p.get("id")] = path_bbox(p.get("d", ""))
    boxes = []  # (substring group id or None, x0, y0, x1, y1), SVG y down
    uses = []
    ids = set()  # every group id in the file, inked or not

    def walk(el, gid):
        tag = el.tag.split("}")[1]
        if tag == "g" and el.get("id"):
            gid = el.get("id")
            ids.add(gid)
        if tag == "defs":
            return
        if tag == "use":
            ref = (el.get("{http://www.w3.org/1999/xlink}href") or el.get("href") or "")[1:]
            if ref not in defs:
                raise BrokenReference(f"{path}: <use> of an unknown glyph {ref!r}")
            bb = defs[ref]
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
        raise BrokenReference(f"{path}: no ink")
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
    return {"w": em(x1 - x0), "h": em(y1 - y0), "groups": cent, "ids": ids, "base_how": how}


def check_groups(sv, registered, path):
    """Every registered substring must be a group of the reference: absent means the
    reference is not the string's (abort); present without ink is a real empty substring."""
    absent = [g for g in registered if g not in sv["ids"]]
    if absent:
        raise BrokenReference(f"{path}: registered substring group(s) {absent} absent")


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


# Marks TeX ships after their construct's first argument: a fraction's rule after the
# numerator (TeXbook Appendix G rule 15e: the vlist is numerator, rule, denominator) and
# \underline's rule after its body (rule 10). dvisvgm puts a mark in the substring group
# open at that point of the DVI file, while the library attributes it to the whole
# construct (C1 FD13), so the mark is counted where TeX ships it.
SHIPPED_AFTER_FIRST_ARGUMENT = {"\\frac", "\\dfrac", "\\tfrac", "\\cfrac", "\\underline"}


def mark_offset(item, syntax, tex):
    """The source offset that decides an item's substring group: where TeX ships a rule
    that follows its construct's first argument, else the start of its source."""
    if not item["rule"] or tex is None:
        return item["s0"]
    for k, (_, a, b, kind) in enumerate(syntax):
        if kind == "ItemCmd" and (a, b) == (item["s0"], item["s1"]):
            kids = [n for n in syntax if n[0] == k]
            # syntax offsets are UTF-8 byte offsets into the string
            raw = tex.encode("utf-8")
            name = next((raw[n[1]:n[2]].decode("utf-8").strip() for n in kids if n[3] == "ClauseCommandName"), None)
            args = [n for n in kids if n[3] == "ClauseArgument"]
            if name in SHIPPED_AFTER_FIRST_ARGUMENT and args:
                return args[0][2] - 1
    return item["s0"]


def our_measure(r, groups, centre, tex=None):
    items = r["items"]
    if not items:
        return None
    x0 = min(i["ink"][0] for i in items)
    x1 = max(i["ink"][2] for i in items)
    y0 = min(i["ink"][1] for i in items)
    y1 = max(i["ink"][3] for i in items)
    yb = (y0 + y1) / 2 if centre else 0.0
    syntax = r.get("syntax", [])
    at = [mark_offset(i, syntax, tex) if i["s0"] is not None else None for i in items]
    cent = {}
    for gid, a, b in groups:
        sel = [i for i, o in zip(items, at) if o is not None and a <= o < b]
        if sel:
            gx0 = min(i["ink"][0] for i in sel)
            gx1 = max(i["ink"][2] for i in sel)
            gy0 = min(i["ink"][1] for i in sel)
            gy1 = max(i["ink"][3] for i in sel)
            cent[gid] = ((gx0 + gx1) / 2 - x0, (gy0 + gy1) / 2 - yb)
    return {"w": x1 - x0, "h": y1 - y0, "groups": cent}


def score(sample, ours):
    """One row per drawn string. A string the library fails is a failure of its error
    class; a broken reference raises BrokenReference (the run is not scored)."""
    rows = []
    for k, s in enumerate(sample):
        t = ours[k]
        rec = {"k": k, "n_groups": len(s["groups"]), "pre": s["pre"], "multiline": "\\\\" in s["tex"]}
        svg = reference(s)
        registered = [g for g, _, _ in s["groups"]]
        if t["status"] != "ok" or not t["items"]:
            check_groups(svg_measure(svg), registered, svg)  # the reference must hold even where ours failed
            cls = t["status"] if t["status"] != "ok" else "empty"
            rec.update(status="ours-failed", reasons=["production-" + cls], passed=False, fonts=[])
            rows.append(rec)
            continue
        hint = baseline_hint(t)
        sv = svg_measure(svg, hint)
        check_groups(sv, registered, svg)
        tm = our_measure(t, s["groups"], centre=sv["base_how"] != "glyph", tex=s["tex"])
        rec["base_how"] = sv["base_how"]
        sw = (tm["w"] - sv["w"]) / sv["w"] if sv["w"] else 0.0  # signed: ours wider is positive
        sh = (tm["h"] - sv["h"]) / sv["h"] if sv["h"] else 0.0
        dw, dh = abs(sw), abs(sh)
        worst, missing, empty = 0.0, [], 0
        for g in registered:
            if g not in sv["groups"] and g not in tm["groups"]:
                empty += 1  # an empty substring on both sides
                continue
            if g not in sv["groups"] or g not in tm["groups"]:
                missing.append(g)
                continue
            a, b = sv["groups"][g], tm["groups"][g]
            worst = max(worst, math.hypot(a[0] - b[0], a[1] - b[1]))
        reasons = [n for n, bad in (("width", dw > TOL_SIZE), ("height", dh > TOL_SIZE),
                                    ("group-position", worst > TOL_POS), ("group-missing", bool(missing))) if bad]
        rec.update(status="scored", dw=dw, dh=dh, sw=sw, sh=sh, worst_em=worst, missing=missing, empty_groups=empty, reasons=reasons,
                   passed=not reasons, fonts=sorted({i["font"] for i in t["items"] if i["font"]}))
        rows.append(rec)
    return rows


def summarize(population, rows):
    """Figures over every drawn row: the rate's denominator is the draw."""
    sc = [r for r in rows if r["status"] == "scored"]
    failed = [r for r in rows if not r["passed"]]
    return {
        "population": population,
        "n": len(rows),
        "pass": sum(r["passed"] for r in rows),
        "rate": sum(r["passed"] for r in rows) / len(rows) if rows else None,
        "fail": len(failed),
        "fail_reasons": dict(collections.Counter(x for r in failed for x in r["reasons"])),
        "failed_strings_by_reasons": dict(collections.Counter("+".join(r["reasons"]) for r in failed)),
        "production_failures": dict(collections.Counter(r["reasons"][0] for r in rows if r["status"] == "ours-failed")),
        "measured": len(sc),
        "empty_groups": sum(r.get("empty_groups", 0) for r in sc),
        "multi_group": sum(1 for r in rows if r["n_groups"] > 1),
        "multi_group_pass": sum(1 for r in rows if r["n_groups"] > 1 and r["passed"]),
        "baseline_from_glyph": sum(1 for r in sc if r.get("base_how") == "glyph"),
        "nonstandard_preamble": sum(1 for r in rows if set(r["pre"]) - {"english", "babel", "amsmath", "amssymb"}),
        "fonts_drawn": dict(collections.Counter(f for r in sc for f in r["fonts"])),
        "failure_profile": profile(failed),
    }


TEXT_FACE = "PalladionText-"  # the text face's PostScript names (src/world.rs, FACES)


def profile(failed):
    """What the measures say about the failures, without their strings: the direction of
    each size failure, and the subgroups the failures fall in."""
    sc = [r for r in failed if r["status"] == "scored"]
    side = lambda v, pos, neg: pos if v > 0 else neg
    return {
        "width": dict(collections.Counter(side(r["sw"], "ours-wider", "ours-narrower") for r in sc if "width" in r["reasons"])),
        "height": dict(collections.Counter(side(r["sh"], "ours-taller", "ours-shorter") for r in sc if "height" in r["reasons"])),
        "position_em": dict(collections.Counter(
            "0.15-0.25" if r["worst_em"] <= 0.25 else "0.25-0.5" if r["worst_em"] <= 0.5 else "over-0.5"
            for r in sc if "group-position" in r["reasons"])),
        "set_text": sum(1 for r in sc if any(f.startswith(TEXT_FACE) for f in r["fonts"])),
        "multiline": sum(1 for r in failed if r["multiline"]),
        "multi_group": sum(1 for r in failed if r["n_groups"] > 1),
        "nonstandard_preamble": sum(1 for r in failed if set(r["pre"]) - {"english", "babel", "amsmath", "amssymb"}),
        "baseline_fallback": sum(1 for r in sc if r.get("base_how") != "glyph"),
    }


RUNS = os.path.expanduser("~/.local/share/palladion-k3")
SKIPPED = 77


def reference(s):
    """The .svg Manim rendered beside a sample entry's .tex."""
    return os.path.realpath(s["rep"])[:-4] + ".svg"


def skip(reason):
    """Without the owner's data there is nothing to score: say so, loudly, and exit 77.
    (Data that is present but partial or broken still aborts the run: BrokenReference.)"""
    print(f"SKIPPED: {reason}", file=sys.stderr)
    raise SystemExit(SKIPPED)


def make_run_dir(base=RUNS, prefix="manim"):
    """A fresh private directory (0700) for one run's per-string results, created by
    this tool under `base`; an existing entry is never reused."""
    os.makedirs(base, mode=0o700, exist_ok=True)
    stamp = time.strftime("%Y%m%d-%H%M%S", time.gmtime())
    for n in range(100):
        d = os.path.join(base, f"{prefix}-{stamp}-{os.getpid()}-{n}")
        try:
            os.mkdir(d, 0o700)
            return d
        except FileExistsError:
            continue
    raise SystemExit(f"no fresh run directory under {base}")


def write_new(path, text):
    """Write a file that must not exist yet, never through a symbolic link."""
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(text)


def main(argv):
    rows_wanted = "--rows" in argv
    args = [a for a in argv if a != "--rows"]
    if len(args) != 3 or args[1] != "--bin":
        raise SystemExit(__doc__)
    sample_path, binary = args[0], args[2]
    if not os.path.isfile(sample_path):
        skip(f"the sample {os.path.basename(sample_path)} is not on this machine")
    with open(sample_path) as f:
        S = json.load(f)
    sample = S["sample"]
    if sample and not any(os.path.isfile(reference(s)) for s in sample):
        skip("the owner's Tex cache the sample names is not on this machine")
    lines = "".join(json.dumps({"id": k, "tex": s["tex"]}) + "\n" for k, s in enumerate(sample))
    run = subprocess.run([binary, "items"], input=lines, capture_output=True, text=True, check=True)
    ours = [json.loads(l) for l in run.stdout.splitlines()]
    for o in ours:  # the measure reads drawn items only
        o["items"] = [i for i in o.get("items", []) if i["ink"] is not None]
    assert len(ours) == len(sample) and all(o["id"] == k for k, o in enumerate(ours))
    try:
        rows = score(sample, ours)
    except BrokenReference as e:
        raise SystemExit(f"reference input broken, no score: {e}")
    summ = summarize(S["population"], rows)
    text = json.dumps(summ, indent=1)
    if rows_wanted:
        d = make_run_dir()
        write_new(os.path.join(d, "scores.jsonl"), "".join(json.dumps(r) + "\n" for r in rows))
        write_new(os.path.join(d, "summary.json"), text)
        print(f"per-string results: {d}", file=sys.stderr)
    print(text)


if __name__ == "__main__":
    main(sys.argv[1:])
