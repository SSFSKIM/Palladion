"""Reads importtime-*.txt, sites.json and touch-*.json (probe.py) into the proposal's tables (V10 for C3, 2026-12-12).
python3 -I analyze.py RESDIR REPO"""
import json, os, re, sys, collections as C
R, REPO = sys.argv[1], sys.argv[2]
SCENES = ["foundation_seams", "expr_surface", "vertex_form", "circle_area", "camera_pixels"]
P = print
# --- importtime: the run with the smallest total
runs = []
for i in range(1, 6):
    rows = []
    for l in open(f"{R}/importtime-{i}.txt"):
        m = re.match(r"import time:\s+(\d+) \|\s+(\d+) \|( *)(\S+)", l)
        if m:
            rows.append((int(m[1]), int(m[2]), len(m[3]) // 2, m[4]))
    runs.append((next(r[1] for r in rows if r[3] == "palladion" and r[2] == 0), i, rows))
tot = sorted(runs)
best_total, best_i, rows = tot[0]
self_us = {r[3]: r[0] for r in rows}
cum_us = {r[3]: r[1] for r in rows}
# the importtime tree: parent = the nearest earlier row of smaller depth (importtime prints children before parents)
parent = {}
pending = []  # (depth, name)
for s, c, d, n in rows:
    while pending and pending[-1][0] > d:
        parent[pending.pop()[1]] = n
    pending.append((d, n))
sites = json.load(open(f"{R}/sites.json"))
first_site = {}
all_sites = C.defaultdict(list)
for c in sites["calls"]:
    for m in c["first"]:
        first_site[m] = c
for c in sites["calls"]:
    base = c["name"]
    if c["level"] and c["in"]:
        pkg = c["in"] if c["file"] and c["file"].endswith("__init__.py") else c["in"].rsplit(".", 1)[0]
        for _ in range(c["level"] - 1):
            pkg = pkg.rsplit(".", 1)[0]
        base = pkg + ("." + c["name"] if c["name"] else "")
    targets = [base] + [base + "." + f for f in c["from"] if f != "*"]
    for t in targets:
        all_sites[t].append(c)
def rel(f):
    if not f:
        return "?"
    if f.startswith(REPO):
        return os.path.relpath(f, REPO)
    if "site-packages/" in f:
        return f.split("site-packages/", 1)[1]
    if "/lib/python3" in f:
        return "stdlib/" + f.split("/lib/python3.12/", 1)[-1]
    return os.path.basename(f)
def site(m):
    c = first_site.get(m)
    if not c:
        return "-"
    return f"{rel(c['file'])}:{c['line']} ({c['in']})"
group = lambda n: ("palladion." + n.split(".")[1]) if n.startswith("palladion.") and n.count(".") >= 1 else n.split(".")[0]
OWN = {"core": "C1 (former; asked of main)", "expr": "C1 (former; asked of main)", "ir": "C1 (former; asked of main)",
       "client": "C1 (former; asked of main)", "runner": "C1 (former; asked of main)", "__init__": "C1 (former; asked of main)",
       "narration": "not in FD2's list (C6's narration seam?): ask", "generation": "not in FD2's list: ask"}
def owner(path):
    if not path.startswith("python/palladion/"):
        return "-"
    rest = path[len("python/palladion/"):]
    head = rest.split("/")[0].removesuffix(".py")
    return OWN.get(head, "C3")
# --- touch
touched_files = C.Counter()
imported_in = C.defaultdict(set)
for s in SCENES:
    t = json.load(open(f"{R}/touch-{s}.json"))
    assert t["rc"] in (0, None), (s, t["rc"])
    for f in t["touched_files"]:
        touched_files[f] += 1
    for m in t["after_imports"]:
        imported_in[m].add(s)
modfile = {k: v for k, v in sites["modules"].items()}
for s in SCENES:
    modfile.update({k: v for k, v in json.load(open(f"{R}/touch-{s}.json"))["after_imports"].items() if v})
touched = lambda m: modfile.get(m) in touched_files
# names bound by from-imports in another module: a module read for a name
name_read = C.defaultdict(set)
for c in sites["calls"]:
    if c["from"] and c["in"]:
        name_read[c["name"]].add(c["in"])
# --- 1: tables
P("## 1. `python -X importtime -c \"import palladion\"`, five runs (totals, ms): " +
  ", ".join(f"{t / 1000:.1f}" for t, _, _ in sorted(runs, key=lambda x: x[1])) + f"; the smallest, run {best_i}, is read below.")
P("# Self and cumulative times are importtime's, in ms; 'first imported at' is the statement that first imported it (probe.py sites).")
g_self = C.Counter(); g_n = C.Counter()
for s, c, d, n in rows:
    g_self[group(n)] += s; g_n[group(n)] += 1
P("")
P("### By top-level group, self time summed (groups above 1 ms)")
P(f"{'group':34} {'self ms':>8} {'modules':>8}  first imported at")
for g, v in g_self.most_common():
    if v < 1000:
        break
    P(f"{g:34} {v / 1000:8.1f} {g_n[g]:8d}  {site(g) if g in first_site else site(min((n for n in first_site if group(n) == g), key=len, default=g))}")
P("")
P("### Top 30 modules by self time")
P(f"{'module':48} {'self ms':>8} {'cum ms':>8}  first imported at")
for s, c, d, n in sorted(rows, key=lambda r: -r[0])[:30]:
    P(f"{n:48} {s / 1000:8.1f} {c / 1000:8.1f}  {site(n)}")
P("")
P("### Top 30 modules by cumulative time (importtime's tree: a module's cumulative includes what it first imported)")
P(f"{'module':48} {'cum ms':>8} {'self ms':>8}  first imported at")
for s, c, d, n in sorted(rows, key=lambda r: -r[1])[:30]:
    P(f"{n:48} {c / 1000:8.1f} {s / 1000:8.1f}  {site(n)}")
P("")
P("### Standard-library packages above 1 ms (self summed over the package's modules), with the statement that first imports the package")
P(f"{'package':28} {'self ms':>8} {'cum ms':>8}  first imported at")
std = C.Counter()
for s, c, d, n in rows:
    f = modfile.get(n) or ""
    if ("/lib/python3" in f and "site-packages" not in f) or (not f and not n.startswith(("numpy", "palladion", "flatbuffers"))):
        std[n.split(".")[0]] += s
for g, v in std.most_common():
    if v < 1000:
        break
    P(f"{g:28} {v / 1000:8.1f} {cum_us.get(g, 0) / 1000:8.1f}  {site(g)}")
P("")
P("### The standard-library modules named in the ask: self and cumulative ms, and the statement that first imports each")
for n in ("ctypes", "decimal", "ipaddress", "dis", "inspect", "bz2", "lzma", "gettext", "locale", "pickle", "subprocess", "tomllib",
          "hashlib", "fractions", "urllib", "argparse", "tempfile", "shutil", "platform", "datetime", "random", "typing"):
    P(f"  {n:12} {self_us.get(n, 0) / 1000:6.2f} {cum_us.get(n, 0) / 1000:6.2f}  {site(n)}{'' if n in self_us else '  (not imported by import palladion)'}")
# --- 2: untouched
P("")
P("## 2. Imported before the scene's construction and never touched by its build (all five supported scenes)")
P("# A run per scene: probe.py touch. Touched = some code object of the module's file started after the script's leading")
P("# imports, through construction, to_wire() and the build submitted to the daemon (`scene.py --out DIR`).")
P("# It cannot see: a module read only for a name or constant (marked 'names read by'), C functions called directly, and")
P("# import-time effects (registrations), which ran before monitoring; nor what other scenes, or other run flags (render,")
P("# lint, encode), would touch.")
u = []
for s, c, d, n in rows:
    if n in modfile and not touched(n) and all(sc in imported_in[n] for sc in SCENES):
        u.append((n, s, c))
P(f"modules imported by `import palladion`: {len(rows)}; untouched in all five: {len(u)}, self {sum(x[1] for x in u) / 1000:.1f} ms of "
  f"{sum(r[0] for r in rows) / 1000:.1f} ms")
by_g = C.Counter(); by_gn = C.Counter()
for n, s, c in u:
    by_g[group(n)] += s; by_gn[group(n)] += 1
P(f"{'group':34} {'untouched self ms':>18} {'modules':>8}")
for g, v in by_g.most_common(25):
    P(f"{g:34} {v / 1000:18.1f} {by_gn[g]:8d}")
# subtrees wholly untouched: candidates
def sub(n):
    out = [n]
    for k_, v in parent.items():
        if v == n:
            out += sub(k_)
    return out
P("")
P("## 3. Candidates to defer: untouched modules whose whole first-import subtree is untouched in all five scenes")
P("# Ranked by the subtree's self time (what deferring the one import statement removes, if no other eager importer")
P("# remains: 'other eager sites' lists the statements in palladion that import it too, each needing the same change).")
cands = []
U = {x[0] for x in u}
for s, c, d, n in rows:
    if n not in U:
        continue
    tree_ = sub(n)
    if not all(t in U for t in tree_):
        continue
    if parent.get(n) in U and all(t in U for t in sub(parent[n])):
        continue  # its parent is the candidate
    if any(touched(m) for m in modfile if m.startswith(n + ".")):
        continue  # a package whose submodule the build touches: its __init__ runs whenever the submodule is imported
    cands.append((sum(self_us.get(t, 0) for t in tree_), n, len(tree_)))
cands.sort(reverse=True)
tot_save = 0
ours, theirs = [], []
for sv, n, k_ in cands:
    fs = first_site.get(n)
    (ours if fs and fs["file"] and fs["file"].startswith(REPO + "/python/") else theirs).append((sv, n, k_))
clean = 0
for i, (sv, n, k_) in enumerate(ours):
    if sv < 300:
        break
    fs = first_site.get(n)
    src = rel(fs["file"]) if fs else "?"
    others = sorted({f"{rel(c['file'])}:{c['line']}" for c in all_sites.get(n, []) if c is not fs and c["file"] and REPO in c["file"]})
    reads = sorted(name_read.get(n, ()))
    tot_save += sv
    clean += sv if not reads else 0
    form = ("module-level __getattr__ in the importer (its names are read by from-imports)" if reads
            else "a function-level import where it is used")
    P(f"{i + 1:2}. {n}  subtree {k_} modules, self {sv / 1000:.1f} ms; first imported at {site(n)}; file owner: {owner(src)}")
    if others:
        P(f"    other eager sites in palladion: {', '.join(others[:8])}{' ...' if len(others) > 8 else ''}")
    if reads:
        P(f"    names read by (from-import): {', '.join(reads[:8])}{' ...' if len(reads) > 8 else ''}")
    P(f"    form: {form}")
P(f"total of palladion's candidates above 0.3 ms: {tot_save / 1000:.1f} ms; of which with no from-import of its names: {clean / 1000:.1f} ms")
P("")
P("### Untouched subtrees first imported by numpy or the standard library (not palladion's to defer; listed for scale)")
for sv, n, k_ in theirs:
    if sv >= 300:
        P(f"  {n}: subtree {k_}, self {sv / 1000:.1f} ms; first imported at {site(n)}")
json.dump({"best": best_i, "cands": cands, "untouched": u}, open(f"{R}/analysis.json", "w"))
