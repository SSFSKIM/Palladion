"""The lag PR's refusals among the exact-pass scenes, split (M1 for V10 and C3, 2026-12-17): a run of the mirror (the ratio
rerun's lag record, decided by ratio_summary.lag_refused) read beside the source at each refused site.

    python3 lag_split.py ratio.jsonl sum-settled-verdicts.jsonl ratio_summary.py REFROOT OUT.md

Per refused site: its family (fades, growing, Wiggle, warp, pointwise, rotation, CyclicReplace/Swap), its subject (a Text
inside a group, a bare Text, MathTex/Tex, MarkupText, parts), and how the subject was built as far as the source at the
site shows (the animation call's first argument, a name resolved to its last assignment before the site in the same
function): a literal typeset, a literal VGroup(...) (of names or calls), a comprehension or `*list`, a helper's return
value, `.add()` onto it, a slice or index, a loop variable, an attribute. Then K1's strict static rule as V10 relayed it
(a subject bound to Text/MathTex/Tex/MarkupText with literal strings over one glyph, or a literal group holding one
transitively, with an explicit lag_ratio > 0 in the call), and for each site it would not find, the construct that hid
it."""
import ast
import collections as C
import json
import sys
from pathlib import Path

RUN, VERD, RS, ROOT, OUT = sys.argv[1], sys.argv[2], sys.argv[3], Path(sys.argv[4]).expanduser(), sys.argv[5]
ns = {}
fn = next(n for n in ast.parse(open(RS).read()).body if getattr(n, "name", None) == "lag_refused")
exec(compile(ast.Module([fn], []), RS, "exec"), ns)
lag_refused = ns["lag_refused"]

files, builds = {}, set()
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])

sites, buf = [], []
for line in open(RUN):
    d = json.loads(line)
    if d.get("t") != "unit":
        buf.append(d)
        continue
    k = "|".join((d["video"], d["unit"], d["only"][0]))
    if k in builds:
        for r in buf:
            if r.get("t") == "ratio":
                for x in r["lag_glyph"]:
                    why = lag_refused(x)
                    if why:
                        sites.append((k, d["video"], x, why))
    buf = []

TYPESET = {"Text", "MathTex", "Tex", "MarkupText", "Paragraph", "SingleStringMathTex"}
GROUPS = {"VGroup", "Group", "VDict"}
_trees = {}


def tree(path):
    if path not in _trees:
        try:
            _trees[path] = ast.parse(path.read_text())
        except Exception:  # noqa: BLE001
            _trees[path] = None
    return _trees[path]


def fname(f):
    return f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None


def enclosing(t, line):
    """The innermost function and statement holding line."""
    func, stmt = None, None
    for n in ast.walk(t):
        if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)) and n.lineno <= line <= n.end_lineno:
            if func is None or n.lineno >= func.lineno:
                func = n
    for n in ast.walk(func or t):
        if isinstance(n, ast.stmt) and n.lineno <= line <= n.end_lineno and not isinstance(
                n, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef, ast.For, ast.While, ast.If, ast.With, ast.Try)):
            if stmt is None or n.lineno >= stmt.lineno:
                stmt = n
    return func, stmt


def literal_glyphs(call):
    """Glyphs of a typeset call's literal string arguments (non-space characters; TeX commands count as one), or None
    when any argument is not a literal string."""
    n = 0
    for a in call.args:
        if not (isinstance(a, ast.Constant) and isinstance(a.value, str)):
            return None
        s = a.value
        n += sum(1 for ch in s if not ch.isspace() and ch not in "{}^_\\") or 0
    return n


def assigned(func, name, line):
    """The value last assigned to name before line in func (a plain or annotated assignment), else the reason."""
    best = None
    for n in ast.walk(func):
        if isinstance(n, (ast.Assign, ast.AnnAssign)) and n.lineno < line:
            tg = n.targets if isinstance(n, ast.Assign) else [n.target]
            for t in tg:
                if isinstance(t, ast.Name) and t.id == name and (best is None or n.lineno > best.lineno):
                    best = n
                elif isinstance(t, ast.Tuple) and any(isinstance(e, ast.Name) and e.id == name for e in t.elts):
                    if best is None or n.lineno > best.lineno:
                        best = ("tuple unpacking", n.lineno)
        if isinstance(n, (ast.For, ast.comprehension)):
            tgt = n.target
            names = [tgt] if isinstance(tgt, ast.Name) else getattr(tgt, "elts", [])
            if any(isinstance(e, ast.Name) and e.id == name for e in names) and getattr(n, "lineno", 0) < line:
                if best is None or isinstance(best, tuple) or n.lineno > best.lineno:
                    best = ("a loop variable", n.lineno)
    if best is None:
        args = func.args
        if any(a.arg == name for a in args.args + args.kwonlyargs):
            return "a parameter"
        return "not assigned in the function"
    if isinstance(best, tuple):
        return best[0]
    return best.value


def built(expr, func, line, depth=0):
    """(how the subject was built, K1-strict match: True/False, the construct that hides it from K1 or None)."""
    if isinstance(expr, ast.Subscript):
        return "a slice or index", False, "a slice or index of a typeset"
    if isinstance(expr, ast.Attribute):
        return "an attribute", False, "an attribute (self.x), not a local binding"
    if isinstance(expr, ast.Call):
        f = fname(expr.func)
        if f in TYPESET:
            g = literal_glyphs(expr)
            if g is None:
                return "a typeset of non-literal strings", False, "a typeset built from non-literal strings"
            return "a literal typeset", g > 1, None if g > 1 else "one glyph by the literal count"
        if f in GROUPS:
            if any(isinstance(a, ast.Starred) for a in expr.args):
                return "a comprehension or *list", False, "a group built from *list"
            if any(isinstance(a, (ast.ListComp, ast.GeneratorExp)) for a in expr.args):
                return "a comprehension or *list", False, "a group built from a comprehension"
            kinds, hit, hide = [], False, []
            for a in expr.args:
                h, m, why = built(a, func, line, depth + 1) if depth < 3 else ("deep", False, "nested too deep")
                kinds.append("name" if isinstance(a, ast.Name) else "call" if isinstance(a, ast.Call) else
                             type(a).__name__)
                hit |= m
                if why:
                    hide.append(why)
            how = "a literal VGroup(...) of " + "/".join(sorted(set(kinds)))
            return how, hit, None if hit else ("; ".join(sorted(set(hide))) or "no typeset member found")
        if isinstance(expr.func, ast.Attribute) and expr.func.attr in ("copy", "arrange", "next_to", "move_to", "scale",
                                                                       "shift", "set_color", "to_edge", "to_corner"):
            h, m, why = built(expr.func.value, func, line, depth + 1) if depth < 3 else ("deep", False, "deep")
            return h + f" (.{expr.func.attr}())", m, why
        return "a helper's return value", False, f"a helper's return value ({f})"
    if isinstance(expr, ast.Name) and func is not None:
        v = assigned(func, expr.id, line)
        adds = any(isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr in ("add", "add_to_back")
                   and isinstance(n.func.value, ast.Name) and n.func.value.id == expr.id and n.lineno < line
                   for n in ast.walk(func))
        if isinstance(v, str):
            return v, False, v
        h, m, why = built(v, func, line, depth + 1) if depth < 3 else ("deep", False, "deep")
        if adds:
            return h + " + .add()", m, why or (None if m else ".add() onto it")
        return h, m, why
    return type(expr).__name__, False, f"a {type(expr).__name__}"


def explicit_lag(call):
    return any(k.arg == "lag_ratio" and isinstance(k.value, ast.Constant) and isinstance(k.value.value, (int, float))
               and k.value.value > 0 for k in call.keywords)


rows = []
for k, video, x, why in sites:
    rel, _, ln = x["line"].rpartition(":")
    path = ROOT / video / "source" / rel
    t = tree(path)
    how, k1, hide = "source not read", False, "source not read"
    if t is not None:
        func, stmt = enclosing(t, int(ln))
        calls = [n for n in ast.walk(stmt or t) if isinstance(n, ast.Call) and fname(n.func) in (x["form"], x.get("base"))
                 and (stmt is not None or n.lineno == int(ln))]
        if calls:
            call = calls[0]
            subj = call.args[0] if call.args else next((kw.value for kw in call.keywords if kw.arg == "mobject"), None)
            if subj is None:
                how, hide = "no subject argument", "no subject argument"
            else:
                how, k1, hide = built(subj, func, int(ln))
                if k1 and not explicit_lag(call):
                    k1, hide = False, "lag_ratio not an explicit literal in the call"
        else:
            how, hide = f"no {x['form']}(...) call at the site", "the form is not called at the site's statement"
    ts = [c for c, n in x["typesets"] if c != "SingleStringMathTex" and n > 1] or [c for c, _ in x["typesets"]]
    if x["kind"].startswith("part of"):
        subj = "parts"
    elif x["kind"] == "group":
        subj = ("a Text inside a group" if "Text" in ts or "Paragraph" in ts else
                "MathTex/Tex inside a group" if ("MathTex" in ts or "Tex" in ts) else
                "MarkupText inside a group" if "MarkupText" in ts else "a group, " + "/".join(ts))
    elif x["kind"] in ("Text", "Paragraph"):
        subj = "a bare Text"
    elif x["kind"] in ("MathTex", "Tex", "SingleStringMathTex"):
        subj = "MathTex/Tex"
    elif x["kind"] == "MarkupText":
        subj = "MarkupText"
    else:
        subj = x["kind"]
    rows.append({"key": k, "line": x["line"], "form": x["form"], "family": x["family"], "subject": subj,
                 "kind": x["kind"], "typesets": x["typesets"], "lag_ratio": x["lag_ratio"], "why": why, "how": how,
                 "k1": k1, "hidden_by": None if k1 else hide})


def sf(keys):
    keys = set(keys)
    return f"{len(keys)} [{sum(files[k] for k in keys)}]"


def table(title, field, labels=None):
    by = C.defaultdict(list)
    for r in rows:
        by[r[field] if labels is None else labels(r)].append(r)
    out = [f"### {title}", "", "| | scenes [files] | sites |", "|---|---|---|"]
    for lab, rs in sorted(by.items(), key=lambda kv: -len({r['key'] for r in kv[1]})):
        out.append(f"| {lab} | {sf(r['key'] for r in rs)} | {len(rs)} |")
    return out + [""]


L = ["# The lag PR's refusals among the exact-pass scenes, split (a run of the mirror, source read at each site)", "",
     f"Refused by V5's lag PR's rule (`refuse_lagged_glyphs`, ec739621b, as settled): **{sf(r['key'] for r in rows)}**,"
     f" {len(rows)} sites (sites deduplicated per scene by line and fields), of the {sf(builds)} that build on exact.",
     ""]
L += table("By family", "family", lambda r: "fades" if r["family"] == "fading" else r["family"])
L += table("By subject", "subject")
L += table("By how the subject was built (the source at the site)", "how")
k1 = [r for r in rows if r["k1"]]
L += ["### Against K1's strict static rule (0–1 [0–1])", "",
      f"K1's rule, as relayed, finds {sf(r['key'] for r in k1)} ({len(k1)} sites) of these; it misses "
      f"{sf(r['key'] for r in rows if not r['k1'])} ({len(rows) - len(k1)} sites). What hid them:", ""]
hid = C.defaultdict(list)
for r in rows:
    if not r["k1"]:
        hid[r["hidden_by"]].append(r)
L += ["| construct | scenes [files] | sites |", "|---|---|---|"]
for h, rs in sorted(hid.items(), key=lambda kv: -len(kv[1])):
    L.append(f"| {h} | {sf(r['key'] for r in rs)} | {len(rs)} |")
L += ["", "### Every refused site", ""]
for r in rows:
    L.append(f"- `{r['key']}` {r['line']}: {r['form']}(lag_ratio={r['lag_ratio']:.3g}), {r['subject']} "
             f"{r['typesets']}: {r['why']}; built as {r['how']}; K1 {'finds it' if r['k1'] else 'misses it: ' + str(r['hidden_by'])}")
open(OUT, "w").write("\n".join(L) + "\n")
json.dump(rows, open(OUT.rsplit(".", 1)[0] + ".json", "w"), indent=0)
print("\n".join(L[:80]))
