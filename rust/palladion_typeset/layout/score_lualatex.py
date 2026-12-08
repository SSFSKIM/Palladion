"""Equation layout against LuaLaTeX: S2's first-registration measure, through the
production library, for information beside K3.b's figure against Manim (C1 FD13).

usage: score_lualatex.py SAMPLE_JSONL --bin PLD_TYPESET_CORPUS [--rows]

SAMPLE_JSONL is a drawn sample, one {"id", "tex"} per line: S2 drew its first
registration's 200 (seed 20261206) and the third registration's holdout (seed 20261208)
into such files, read in place; this tool never draws.

Reference (S2 findings 3.1, 3.3a): LuaLaTeX with unicode-math, New Computer Modern Math
(TeX Live's NewCMMath-Regular.otf) at 10 pt, display style, multi-line strings in
aligned[t]. Top-level terms are the root's children in the library's syntax tree that
produce ink, a text run split into its characters; on the LaTeX side a term's membership is
a LuaTeX attribute set before it and read back from the final node list (measure.lua). A
glyph's box is its shaped advance (kerning included, as S2's x_advance) by its ink height
and depth, a rule's its ink; a term's
centre is the centre of its boxes, in em from the left end of the baseline. A string passes
when the box width and the total height are within 5% of LaTeX's and every term's centre is
within 0.15 em of its LaTeX position. A string LaTeX cannot typeset counts against neither
side, as registered; one the library fails is reported, as S2 did.

The tool prints aggregate figures only; with --rows it also writes per-string results into a
fresh private directory under ~/.local/share/palladion-k3/. Without lualatex or the sample it
says so on stderr and exits with SKIPPED (77).
"""
import collections
import concurrent.futures as cf
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from score_manim import RUNS, make_run_dir, write_new  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
LUA = os.path.join(HERE, "measure.lua")
EM_PT = 10.0
TOL_SIZE, TOL_POS = 0.05, 0.15
SKIPPED = 77

PREAMBLE = r"""\documentclass{article}
\usepackage[english]{babel}
\usepackage{amsmath}
\usepackage{amssymb}
\usepackage{unicode-math}
\setmainfont{NewCM10-Regular.otf}
\setmathfont{NewCMMath-Regular.otf}
\newattribute\termattr
\directlua{dofile("%s")}
\begin{document}
"""
NO_ATTR_BEFORE = (r"\limits", r"\nolimits")  # an assignment before these breaks the operator
SKIP = {"TokenWhiteSpace", "TokenLineBreak", "TokenComment", "ItemBlockComment", "TokenAmpersand", "ItemNewLine"}


def terms(syntax):
    """S2's top-level terms over the library's syntax tree (rows (parent, start, end, kind),
    pre-order, node 0 the root): the root's children but whitespace, comments, `&` and
    line breaks, with each text run split into its tokens and a word into its characters.
    The library re-attaches scripts to their last atom, as TeX does, so a scripted run is
    already split."""
    children = collections.defaultdict(list)
    for k, (parent, *_rest) in enumerate(syntax):
        children[parent].append(k)
    out = []
    for k in children[0]:
        kind = syntax[k][3]
        if kind in SKIP:
            continue
        if kind != "ItemText":
            out.append((syntax[k][1], syntax[k][2]))
            continue
        for c in children[k]:
            ck = syntax[c][3]
            if ck in SKIP:
                continue
            chars = [d for d in children[c] if syntax[d][3] == "Char"] if ck == "TokenWord" else []
            out += [(syntax[d][1], syntax[d][2]) for d in chars] or [(syntax[c][1], syntax[c][2])]
    return out


def our_items(r):
    """(x0, y0, x1, y1, source start) per item, in em."""
    out = []
    for i in r["items"]:
        x0, y0, x1, y1 = i["ink"]
        if not i["rule"] and i["adv"] is not None:
            x0, x1 = i["x"], i["x"] + i["adv"]
        out.append((x0, y0, x1, y1, i["s0"]))
    return out


def centres(boxes):
    acc = {}
    for k, x0, y0, x1, y1 in boxes:
        if k is None or k < 0:
            continue
        b = acc.setdefault(k, [1e9, 1e9, -1e9, -1e9])
        b[0], b[1], b[2], b[3] = min(b[0], x0), min(b[1], y0), max(b[2], x1), max(b[3], y1)
    return {k: ((b[0] + b[2]) / 2, (b[1] + b[3]) / 2) for k, b in acc.items()}


def score_one(r, t, lat):
    """S2's compare.py score, registered tolerance. `r`: ours; `t`: its terms; `lat`: LaTeX's
    measure in pt."""
    def term_of(s0):
        if s0 is None:
            return None
        return next((n for n, (a, b) in enumerate(t) if a <= s0 < b), None)

    tc = centres([(term_of(s0), x0, y0, x1, y1) for x0, y0, x1, y1, s0 in our_items(r)])
    lc = centres([(i["term"], i["x0"] / EM_PT, i["y0"] / EM_PT, i["x1"] / EM_PT, i["y1"] / EM_PT) for i in lat["items"]])
    tw, th = r["box"][0], r["box"][1] + r["box"][2]
    lw, lh = lat["width"] / EM_PT, (lat["height"] + lat["depth"]) / EM_PT
    sw = (tw - lw) / lw if lw else (0.0 if tw == 0 else 1.0)
    sh = (th - lh) / lh if lh else (0.0 if th == 0 else 1.0)
    worst, missing = 0.0, []
    for k in sorted(set(tc) | set(lc)):
        if k not in tc or k not in lc:
            missing.append(k)
            continue
        worst = max(worst, ((tc[k][0] - lc[k][0]) ** 2 + (tc[k][1] - lc[k][1]) ** 2) ** 0.5)
    reasons = [n for n, bad in (("width", abs(sw) > TOL_SIZE), ("height", abs(sh) > TOL_SIZE),
                                ("term-position", worst > TOL_POS), ("term-missing", bool(missing))) if bad]
    return {"sw": sw, "sh": sh, "worst_em": worst, "missing": missing, "n_terms": len(t),
            "reasons": reasons, "passed": not reasons}


def instrument(tex, terms_):
    b = tex.encode("utf-8")
    out, pos = [], 0
    for k, (l0, l1) in enumerate(terms_):
        out.append(b[pos:l0])
        seg = b[l0:l1]
        if not any(seg.startswith(x.encode()) for x in NO_ATTR_BEFORE):
            out.append((r"\termattr=%d " % k).encode())
        out.append(seg)
        pos = l1
    out.append(b[pos:])
    return b"".join(out).decode("utf-8")


def is_multiline(tex):
    return "\\\\" in tex or "&" in tex.replace(r"\&", "")


def latex_measure(tex, terms_, work):
    """LuaLaTeX's box and per-term items for one string (pt), or {"ok": False, "error"}."""
    body = instrument(tex, terms_)
    if is_multiline(tex):
        body = r"\begin{aligned}[t]" + body + r"\end{aligned}"
    d = tempfile.mkdtemp(dir=work)
    doc = (PREAMBLE % LUA) + "\\setbox0=\\hbox{$\\displaystyle " + body + "$}\n" \
        + "\\directlua{pld_measure(0, \"m.json\")}\n\\end{document}\n"
    with open(os.path.join(d, "m.tex"), "w") as f:
        f.write(doc)
    try:
        p = subprocess.run(["lualatex", "-halt-on-error", "-interaction=nonstopmode", "m.tex"],
                           cwd=d, capture_output=True, text=True, timeout=180)
    except subprocess.TimeoutExpired:
        shutil.rmtree(d, ignore_errors=True)
        return {"ok": False, "error": "timeout"}
    outp = os.path.join(d, "m.json")
    if p.returncode != 0 or not os.path.exists(outp):
        i = p.stdout.find("\n! ")
        err = p.stdout[i:i + 300].strip() if i >= 0 else "rc=%d" % p.returncode
        shutil.rmtree(d, ignore_errors=True)
        return {"ok": False, "error": err}
    with open(outp) as f:
        m = json.load(f)
    shutil.rmtree(d, ignore_errors=True)
    m["ok"] = True
    return m


def summarize(rows):
    sc = [r for r in rows if r["status"] == "scored"]
    failed = [r for r in sc if not r["passed"]]
    return {
        "n": len(rows),
        "scored": len(sc),
        "ours_failed": sum(r["status"] == "ours-failed" for r in rows),
        "latex_failed": sum(r["status"] == "latex-failed" for r in rows),
        "pass": len(sc) - len(failed),
        "rate": (len(sc) - len(failed)) / len(sc) if sc else None,
        "fail_reasons": dict(collections.Counter(x for r in failed for x in r["reasons"])),
        "failed_strings_by_reasons": dict(collections.Counter("+".join(r["reasons"]) for r in failed)),
        "multiline": sum(1 for r in sc if r["multiline"]),
        "multiline_pass": sum(1 for r in sc if r["multiline"] and r["passed"]),
    }


def main(argv):
    rows_wanted = "--rows" in argv
    args = [a for a in argv if a != "--rows"]
    if len(args) != 3 or args[1] != "--bin":
        raise SystemExit(__doc__)
    sample_path, binary = args[0], args[2]
    missing = [what for what, ok in (("lualatex", shutil.which("lualatex")), ("the sample", os.path.isfile(sample_path))) if not ok]
    if missing:
        print("SKIPPED: " + " and ".join(missing) + " not on this machine", file=sys.stderr)
        raise SystemExit(SKIPPED)
    with open(sample_path) as f:
        sample = [json.loads(line) for line in f]
    lines = "".join(json.dumps({"id": k, "tex": s["tex"]}) + "\n" for k, s in enumerate(sample))
    run = subprocess.run([binary, "items"], input=lines, capture_output=True, text=True, check=True)
    ours = [json.loads(line) for line in run.stdout.splitlines()]
    for o in ours:  # the measure reads drawn items only
        o["items"] = [i for i in o.get("items", []) if i["ink"] is not None]
    assert len(ours) == len(sample) and all(o["id"] == k for k, o in enumerate(ours))
    tl = [terms(o["syntax"]) if o["status"] == "ok" else None for o in ours]
    os.makedirs(RUNS, mode=0o700, exist_ok=True)
    work = tempfile.mkdtemp(prefix="latex-", dir=RUNS)
    try:
        todo = [k for k, o in enumerate(ours) if o["status"] == "ok"]
        with cf.ThreadPoolExecutor(max_workers=int(os.environ.get("J", "4"))) as ex:
            lat = dict(zip(todo, ex.map(lambda k: latex_measure(sample[k]["tex"], tl[k], work), todo)))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    rows = []
    for k, (s, o) in enumerate(zip(sample, ours)):
        rec = {"k": k, "multiline": is_multiline(s["tex"])}
        if o["status"] != "ok":
            rec.update(status="ours-failed", error=o["status"])
        elif not lat[k]["ok"]:
            rec.update(status="latex-failed", error=lat[k]["error"])
        else:
            rec.update(status="scored", **score_one(o, tl[k], lat[k]))
        rows.append(rec)
    text = json.dumps(summarize(rows), indent=1)
    if rows_wanted:
        d = make_run_dir(prefix="lualatex")
        write_new(os.path.join(d, "scores.jsonl"), "".join(json.dumps(r) + "\n" for r in rows))
        write_new(os.path.join(d, "summary.json"), text)
        print(f"per-string results: {d}", file=sys.stderr)
    print(text)


if __name__ == "__main__":
    main(sys.argv[1:])
