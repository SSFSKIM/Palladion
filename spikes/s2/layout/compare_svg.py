"""Second registered layout sample (S2): Typst vs Manim's own LaTeX -> dvisvgm output.

usage: compare_svg.py WORKDIR [--ext]
Population, draw and measures as registered in the findings (seed 20261207). Ink boxes on
both sides; origin = ink left edge, first-line baseline; em = 10 pt (Typst) = 9.9626 bp (SVG).
"""
import glob, hashlib, json, math, os, random, re, subprocess, sys, collections
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
REF = os.path.expanduser("~/.local/share/palladion-manim-ref")
COV = os.path.expanduser("~/.local/share/palladion-spikes/s2/runs/coverage")
EM_BP = 10 * 72 / 72.27
SPECIAL = re.compile(r"\\special\{dvisvgm:raw\s*(<g id='([^']*)'>|</g>)\}")
norm = lambda s: re.sub(r"\s+", " ", s.strip())


def parse_tex(path):
    src = open(path, encoding="utf-8", errors="replace").read()
    m = re.search(r"\\begin\{align\*\}(.*?)\\end\{align\*\}", src, re.S)
    if not m:
        return None
    body = m.group(1).strip("\n")
    out, groups, pos, stack = [], [], 0, []
    for sm in SPECIAL.finditer(body):
        out.append(body[pos:sm.start()])
        cur = len("".join(out).encode())
        if sm.group(2):
            stack.append((sm.group(2), cur))
        elif stack:
            gid, st = stack.pop()
            groups.append((gid, st, cur))
        pos = sm.end()
    out.append(body[pos:])
    s = "".join(out)
    pre = re.findall(r"\\usepackage(?:\[[^\]]*\])?\{([^}]*)\}", src[:m.start()])
    return s, groups, pre


def population():
    texs = {json.loads(l)["id"]: json.loads(l)["tex"] for l in open(os.path.join(COV, "in.jsonl"))}
    nat = {json.loads(l)["id"]: json.loads(l)["status"] for l in open(os.path.join(COV, "native.jsonl"))}
    ok = {norm(t) for i, t in texs.items() if nat[i] == "ok"}
    by = {}
    for tex in glob.glob(os.path.join(REF, "*/source/media/Tex/*.tex")):
        real = os.path.realpath(tex)
        if not os.path.exists(real[:-4] + ".svg"):
            continue
        p = parse_tex(real)
        if not p or not p[0].strip():
            continue
        by.setdefault(norm(p[0]), set()).add(os.path.abspath(tex))
    pop = []
    for k, paths in by.items():
        if k in ok:
            rep = sorted(paths)[0]
            s, groups, pre = parse_tex(os.path.realpath(rep))
            pop.append({"tex": s, "rep": rep, "groups": groups, "pre": pre})
    pop.sort(key=lambda r: hashlib.sha256(r["tex"].encode("utf-8")).hexdigest())
    return pop


# --- SVG ink measurement -------------------------------------------------------------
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
    toks = TOK.findall(d)
    i, cmd = 0, None
    x = y = sx = sy = 0.0
    lx = ly = None
    xs, ys = [], []
    def num():
        nonlocal i
        v = float(toks[i]); i += 1; return v
    while i < len(toks):
        if re.match(r"[A-Za-z]", toks[i]):
            cmd = toks[i]; i += 1
            if cmd in "Zz":
                x, y = sx, sy; continue
        rel = cmd.islower(); C = cmd.upper()
        ox, oy = (x, y) if rel else (0, 0)
        if C == "M":
            x, y = ox + num(), oy + num(); sx, sy = x, y; xs.append(x); ys.append(y); cmd = "l" if rel else "L"
        elif C == "L":
            x, y = ox + num(), oy + num(); xs.append(x); ys.append(y)
        elif C == "H":
            x = ox + num(); xs.append(x); ys.append(y)
        elif C == "V":
            y = oy + num(); xs.append(x); ys.append(y)
        elif C in "CS":
            if C == "C":
                x1, y1 = ox + num(), oy + num()
            else:
                x1, y1 = (2 * x - lx, 2 * y - ly) if lx is not None else (x, y)
            x2, y2, x3, y3 = ox + num(), oy + num(), ox + num(), oy + num()
            a, b = cubic_ext(x, x1, x2, x3); xs += [a, b]
            a, b = cubic_ext(y, y1, y2, y3); ys += [a, b]
            lx, ly = x2, y2; x, y = x3, y3; continue
        elif C in "QT":
            if C == "Q":
                qx, qy = ox + num(), oy + num()
            else:
                qx, qy = (2 * x - lx, 2 * y - ly) if lx is not None else (x, y)
            x3, y3 = ox + num(), oy + num()
            c1 = (x + 2 / 3 * (qx - x), y + 2 / 3 * (qy - y)); c2 = (x3 + 2 / 3 * (qx - x3), y3 + 2 / 3 * (qy - y3))
            a, b = cubic_ext(x, c1[0], c2[0], x3); xs += [a, b]
            a, b = cubic_ext(y, c1[1], c2[1], y3); ys += [a, b]
            lx, ly = qx, qy; x, y = x3, y3; continue
        lx = ly = None
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None


def svg_measure(path, hint=None):
    ns = {"s": "http://www.w3.org/2000/svg", "x": "http://www.w3.org/1999/xlink"}
    root = ET.parse(path).getroot()
    defs = {}
    for p in root.iter("{http://www.w3.org/2000/svg}path"):
        if p.get("id"):
            defs[p.get("id")] = path_bbox(p.get("d", ""))
    boxes = []  # (group id or None, x0, y0, x1, y1)
    uses_y = []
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
            uses_y.append(round(uy, 2))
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
    # Baseline: the y of the glyph <use> of a top-level character atom identified on the
    # Typst side (hint = (char code, occurrence)); dvisvgm names glyphs g<font>-<code>.
    base, how = None, "fallback-centre"
    if hint:
        code, occ = hint
        cand = sorted((u for u in uses if u[0].endswith("-%d" % code)), key=lambda u: u[1])
        if len(cand) > occ:
            base, how = cand[occ][2], "glyph"
    x0 = min(b[1] for b in boxes); y0 = min(b[2] for b in boxes)
    x1 = max(b[3] for b in boxes); y1 = max(b[4] for b in boxes)
    groups = {}
    for g, a, b, c, d in boxes:
        if g is None:
            continue
        G = groups.setdefault(g, [1e9, 1e9, -1e9, -1e9])
        G[0] = min(G[0], a); G[1] = min(G[1], b); G[2] = max(G[2], c); G[3] = max(G[3], d)
    if base is None:
        base = (y0 + y1) / 2  # vertical origin at the ink centre when no anchor glyph exists
    to_em = lambda v: v / EM_BP
    # convert to origin (ink left, baseline), y up, em
    cent = {g: (to_em((v[0] + v[2]) / 2 - x0), to_em(base - (v[1] + v[3]) / 2)) for g, v in groups.items()}
    return {"w": to_em(x1 - x0), "h": to_em(y1 - y0), "groups": cent, "base_how": how}


def ascii_of(ch):
    if not ch or len(ch) != 1:
        return None
    o = ord(ch)
    if 0x1D44E <= o <= 0x1D467: return ord("a") + o - 0x1D44E
    if 0x1D434 <= o <= 0x1D44D: return ord("A") + o - 0x1D434
    if ch == "\u210E": return ord("h")
    if ch in "0123456789=+()[]<>/;!?.,:'": return o
    return None


def baseline_hint(r):
    """(char code, occurrence) of the first glyph of a top-level character term."""
    items = [i for i in r["items"] if i["k"] == "g" and i["l0"] is not None and i["text"]]
    for a, b, kind in r["terms"]:
        if kind != "Char":
            continue
        g = [i for i in items if a <= i["l0"] < b]
        if len(g) != 1 or ascii_of(g[0]["text"]) is None:
            continue
        code = ascii_of(g[0]["text"])
        same = sorted((i for i in items if ascii_of(i["text"]) == code), key=lambda i: i["x0"])
        return code, same.index(g[0]), g[0]
    return None


def typst_measure(r, groups, centre=False):
    items = r["items"]
    if not items:
        return None
    x0 = min(i["ix0"] for i in items); x1 = max(i["ix1"] for i in items)
    y0 = min(i["y0"] for i in items); y1 = max(i["y1"] for i in items)
    yb = (y0 + y1) / 2 if centre else 0.0
    cent = {}
    for gid, a, b in groups:
        sel = [i for i in items if i["l0"] is not None and a <= i["l0"] < b]
        if sel:
            gx0 = min(i["ix0"] for i in sel); gx1 = max(i["ix1"] for i in sel)
            gy0 = min(i["y0"] for i in sel); gy1 = max(i["y1"] for i in sel)
            cent[gid] = (((gx0 + gx1) / 2 - x0) / 10, ((gy0 + gy1) / 2 - yb) / 10)
    return {"w": (x1 - x0) / 10, "h": (y1 - y0) / 10, "groups": cent}


def main():
    wd = sys.argv[1]
    ext = "--ext" in sys.argv
    os.makedirs(wd, exist_ok=True)
    sp = os.path.join(wd, "sample.json")
    if not os.path.exists(sp):
        pop = population()
        sample = random.Random(20261207).sample(pop, 200)
        json.dump({"population": len(pop), "sample": sample}, open(sp, "w"))
    S = json.load(open(sp))
    sample = S["sample"]
    inp = os.path.join(wd, "in.jsonl")
    with open(inp, "w") as f:
        for k, r in enumerate(sample):
            f.write(json.dumps({"id": "v%03d" % k, "tex": r["tex"]}) + "\n")
    tj = os.path.join(wd, "typst.jsonl")
    subprocess.run([sys.executable, os.path.join(HERE, "../harness/supervise.py"), inp, tj, "--native", "--items"] + (["--ext"] if ext else []), check=True, stdout=subprocess.DEVNULL)
    typ = {json.loads(l)["id"]: json.loads(l) for l in open(tj)}
    rows = []
    for k, r in enumerate(sample):
        i = "v%03d" % k
        t = typ[i]
        rec = {"id": i, "rep": r["rep"], "n_groups": len(r["groups"]), "pre": r["pre"]}
        if t["status"] != "ok":
            rec["status"] = "typst-failed"; rows.append(rec); continue
        h = baseline_hint(t["r"])
        sv = svg_measure(os.path.realpath(r["rep"])[:-4] + ".svg", h[:2] if h else None)
        tm = typst_measure(t["r"], r["groups"], centre=(not sv or sv["base_how"] != "glyph"))
        rec["base_how"] = sv["base_how"] if sv else None
        if not sv or not tm:
            rec["status"] = "unmeasurable"; rows.append(rec); continue
        dw = abs(tm["w"] - sv["w"]) / sv["w"] if sv["w"] else 0
        dh = abs(tm["h"] - sv["h"]) / sv["h"] if sv["h"] else 0
        worst, missing = 0.0, []
        for g in sorted(set(sv["groups"]) | set(tm["groups"])):
            if g not in sv["groups"] or g not in tm["groups"]:
                missing.append(g); continue
            a, b = sv["groups"][g], tm["groups"][g]
            worst = max(worst, math.hypot(a[0] - b[0], a[1] - b[1]))
        reasons = [n for n, bad in (("width", dw > .05), ("height", dh > .05), ("group-position", worst > .15), ("group-missing", bool(missing))) if bad]
        rec.update(status="scored", dw=dw, dh=dh, worst_em=worst, missing=missing, reasons=reasons, passed=not reasons,
                   multiline="\\\\" in r["tex"])
        rows.append(rec)
    with open(os.path.join(wd, "scores.jsonl"), "w") as f:
        for r in rows:
            f.write(json.dumps(r) + "\n")
    sc = [r for r in rows if r["status"] == "scored"]
    reasons = collections.Counter(x for r in sc for x in r["reasons"])
    summ = {"population": S["population"], "n": len(rows), "scored": len(sc), "pass": sum(r["passed"] for r in sc),
            "rate": sum(r["passed"] for r in sc) / len(sc) if sc else None, "fail_reasons": dict(reasons),
            "not_scored": collections.Counter(r["status"] for r in rows if r["status"] != "scored"),
            "multi_group": sum(1 for r in sc if r["n_groups"] > 1),
            "baseline_from_glyph": sum(1 for r in sc if r.get("base_how") == "glyph"),
            "multi_group_pass": sum(1 for r in sc if r["n_groups"] > 1 and r["passed"]),
            "nonstandard_preamble": sum(1 for r in sc if set(r["pre"]) - {"english", "babel", "amsmath", "amssymb"}),
            "ext": ext}
    json.dump(summ, open(os.path.join(wd, "summary.json"), "w"), indent=1)
    print(json.dumps(summ, indent=1))


if __name__ == "__main__":
    main()
