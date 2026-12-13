"""R3: a shape match over the owner's Manim scripts. Per file, per top-level class (a scene):
names bound to a plot (an assignment whose right side calls .plot(, .get_graph(,
.plot_parametric_curve(, ParametricFunction(, FunctionGraph( ...), a warp class or method
applied to that name, and a reveal class applied to the same name later in the class.
Text shapes only: nothing is run, aliases and containers (VGroup(graph)) are not followed.
    python3 -I r3_count_warp_reveal.py <reference set>"""
import re, sys, pathlib, collections
ROOT = pathlib.Path(sys.argv[1]).expanduser()  # the reference set of Manim scripts, e.g. ~/.local/share/palladion-manim-ref
PLOT = re.compile(r"^\s*(?:self\.)?([A-Za-z_]\w*)\s*=\s*.*(?:\.plot\(|\.get_graph\(|\.plot_parametric_curve\(|\.plot_polar_graph\(|\bParametricFunction\(|\bFunctionGraph\(|\.plot_implicit_curve\(|\.plot_derivative_graph\(|\.plot_antiderivative_graph\()")
WARP_CLS = ["ApplyMatrix", "Homotopy", "ComplexHomotopy", "SmoothedVectorizedHomotopy", "ApplyWave", "ApplyPointwiseFunction",
            "ApplyComplexFunction", "ApplyFunction", "PhaseFlow", "Wiggle", "ApplyMethod"]
WARP_METH = ["apply_matrix", "apply_function", "apply_complex_function", "apply_points_function_about_point"]
REVEAL_PART = ["Uncreate", "Unwrite", "ShowPassingFlash", "ShowPassingFlashWithThinningStrokeWidth"]
REVEAL_FWD = ["Create", "Write", "DrawBorderThenFill", "ShowCreation"]
def uses(line, names_cls, name):
    out = []
    for c in names_cls:
        if re.search(r"\b%s\([^#]*?(?<![\w.])(?:self\.)?%s\b(?!\s*=)" % (c, re.escape(name)), line):
            out.append(c)
    return out
def meth(line, name):
    out = []
    for m in WARP_METH:
        if re.search(r"\b(?:self\.)?%s(?:\.animate)?(?:\.\w+\([^)]*\))*\.%s\(" % (re.escape(name), m), line):
            out.append(m)
    return out
files = [p for p in ROOT.rglob("*.py") if "_collect" not in p.parts]
tot = collections.Counter(); hits = []; warp_any = collections.Counter()
for p in files:
    try: text = p.read_text(errors="replace")
    except Exception: continue
    tot["files"] += 1
    # split into top-level classes
    parts = re.split(r"(?m)^(?=class\s+\w+)", text)
    for body in parts:
        m = re.match(r"class\s+(\w+)", body)
        if not m: continue
        tot["classes"] += 1
        lines = body.splitlines()
        plots = {}
        for i, l in enumerate(lines):
            pm = PLOT.match(l)
            if pm: plots.setdefault(pm.group(1), i)
        if not plots: continue
        tot["classes with a plot name"] += 1
        tot["plot names"] += len(plots)
        for name, at in plots.items():
            warps = []; partial = []; fwd = []
            for i, l in enumerate(lines):
                if i < at: continue
                for c in uses(l, WARP_CLS, name): warps.append((i, c))
                for c in meth(l, name): warps.append((i, "." + c))
                for c in uses(l, REVEAL_PART, name): partial.append((i, c))
                for c in uses(l, REVEAL_FWD, name): fwd.append((i, c))
            if warps:
                tot["plot names under a warp shape"] += 1
                for _, c in warps: warp_any[c] += 1
                first = min(i for i, _ in warps)
                later_partial = [(i, c) for i, c in partial if i > first]
                later_fwd = [(i, c) for i, c in fwd if i > first]
                if later_partial or later_fwd:
                    tot["plot names: a warp shape, then a reveal shape"] += 1
                    if later_partial: tot["... of which a reverse or flash reveal (Uncreate, Unwrite, ShowPassingFlash)"] += 1
                    hits.append((str(p.relative_to(ROOT)), m.group(1), name, warps[:3], later_partial[:3], later_fwd[:3]))
            if partial: tot["plot names under Uncreate/Unwrite/ShowPassingFlash (any)"] += 1
            if fwd: tot["plot names under Create/Write/DrawBorderThenFill (any)"] += 1
base = collections.Counter()
for p in files:
    t = p.read_text(errors="replace")
    for c in WARP_CLS: base[c] += len(re.findall(r"\b%s\(" % c, t))
    for c in WARP_METH: base["." + c] += len(re.findall(r"\.%s\(" % c, t))
print("warp shapes anywhere in the set (calls):", dict(base))
for k, v in tot.items(): print(f"{v:7d}  {k}")
print("warp shapes on plot names:", dict(warp_any))
for h in hits: print("HIT", h)
# An upper bound that follows no name: scene classes that bind a plot name and contain a warp
# shape (Wiggle left out: it turns and scales the whole mobject) and, on a later line, a
# reverse or flash reveal of anything; and the same with any reveal class.
W = re.compile(r"\b(?:ApplyMatrix|ApplyWave|ApplyPointwiseFunction|ApplyFunction|Homotopy|ComplexHomotopy|PhaseFlow|ApplyComplexFunction)\(|\.apply_matrix\(|\.apply_function\(|\.apply_complex_function\(")
RP = re.compile(r"\b(?:Uncreate|Unwrite|ShowPassingFlash\w*)\(")
RF = re.compile(r"\b(?:Create|Write|DrawBorderThenFill|ShowCreation)\(")
n_w = n_wp = n_wf = 0; where = []
for p in files:
    text = p.read_text(errors="replace")
    for body in re.split(r"(?m)^(?=class\s+\w+)", text):
        m = re.match(r"class\s+(\w+)", body)
        if not m: continue
        lines = body.splitlines()
        if not any(PLOT.match(l) for l in lines): continue
        ws = [i for i, l in enumerate(lines) if W.search(l)]
        if not ws: continue
        n_w += 1
        lp = [i for i, l in enumerate(lines) if i > ws[0] and RP.search(l)]
        lf = [i for i, l in enumerate(lines) if i > ws[0] and RF.search(l)]
        if lp: n_wp += 1; where.append((str(p.relative_to(ROOT)), m.group(1), lines[ws[0]].strip()[:110], lines[lp[0]].strip()[:110]))
        if lf: n_wf += 1
print(f"{n_w:7d}  classes with a plot name and a warp shape on anything")
print(f"{n_wp:7d}  ... and a later Uncreate/Unwrite/ShowPassingFlash of anything")
print(f"{n_wf:7d}  ... and a later Create/Write/DrawBorderThenFill of anything")
for w in where: print("CLASS", w)
