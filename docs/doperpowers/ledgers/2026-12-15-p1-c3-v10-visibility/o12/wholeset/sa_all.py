"""Shapes S and A over the whole owner set (K1 for C3 V10, 2026-12-16): a conservative static shape match, not a run.

Population: glyphs_all.py's (every class defining construct in every .py file under each INDEX.md video's source/,
media/ skipped; distinct scenes the union of copies.py's rules (i) and (ii)). Walk: redraw.py's (the class chain and
the module helpers its methods call by name, sibling modules included). Manim's class names are read statically from
the pinned release's source (manim/animation/**): an animation class is one whose bases reach Animation; an introducer
is one whose __init__ defaults `introducer=True` or passes `introducer=True` up (owner_shapes.py's rule).

S  one play, two leaf animations (flattened through AnimationGroup, LaggedStart, Succession and ChangeSpeed) that write
   one object or overlapping families. One row per writer pair, in the play's order:
     same object          both name x (or the same literal x[i]);
     group and member     one names g, the other a member of g (g[i], or a name g was built from: g = VGroup(a, ...),
                          g.add(a));
     overlapping families two groups built from a shared name;
     parts of one group   g[i] and g[j] whose overlap is unknown statically (e.g. g[i] and g[j], two names).
   Index chains are compared level by level: equal text is the same element; two different constant keys, two
   disjoint constant index ranges (k, a:b), or one name at two constant offsets (k, k - 1) are disjoint, so the pair is
   not a row; a constant range containing another makes group and member, partly overlapping ones overlapping families.
   TransformFromCopy writes its second argument (its first is copied, not written); Wait, Flash, FocusOn, Circumscribe
   and Broadcast write nothing of their argument and are skipped. A pair inside a Succession runs in sequence, not at
   once: its wrappers say so.
   Wrappers: the groups above a writer, ChangeSpeed, and a rate_func on the writer, its group or the play.
A  O12's: ReplacementTransform(s, t) in a play, then s named again (not rebound) by a later morph (A-morph), another
   play (A-play) or self.add (A-add).

    python3 sa_all.py REFROOT REDRAW.py MANIM_PKG_DIR OUTDIR
"""
import ast
import collections as C
import hashlib
import json
import os
import re
import sys

REFROOT, REDRAW, MANIM, OUTDIR = sys.argv[1:5]
os.makedirs(OUTDIR, exist_ok=True)
_src = ast.parse(open(REDRAW).read())
ns = {"ast": ast, "os": os, "C": C, "MOB": set()}
for n in _src.body:  # redraw.py's module walk, taken verbatim (as owner_shapes.py takes it)
    if isinstance(n, (ast.FunctionDef, ast.ClassDef)) and n.name in (
            "parse", "Mod", "mod_for", "sibling", "resolve_name", "class_chain", "method", "enclosing_fns",
            "root_name") or isinstance(n, ast.Assign) and any(getattr(t, "id", "") == "_mods" for t in n.targets):
        exec(compile(ast.Module([n], []), "redraw.py", "exec"), ns)
mod_for, resolve_name, class_chain = ns["mod_for"], ns["resolve_name"], ns["class_chain"]

# -- Manim's animation classes and introducers, statically from the release's source
CLS = {}
for dp, _d, fs in os.walk(os.path.join(MANIM, "animation")):
    for f in fs:
        if f.endswith(".py"):
            p = os.path.join(dp, f)
            t = open(p).read()
            for n in ast.walk(ast.parse(t)):
                if isinstance(n, ast.ClassDef):
                    CLS.setdefault(n.name, (n, t))


def _bases(name):
    n, _t = CLS[name]
    return [b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else None for b in n.bases]


def _mro(name, seen=()):
    out = [name]
    for b in _bases(name):
        if b in CLS and b not in seen and b != name:
            out += [x for x in _mro(b, seen + (name,)) if x not in out]
    return out


ANIM = {k for k in CLS if "Animation" in _mro(k)}


def _init(name):
    n, t = CLS[name]
    return next((f for f in n.body if isinstance(f, ast.FunctionDef) and f.name == "__init__"), None), t


def _intro(name):
    for k in _mro(name):  # the first __init__ with an `introducer` parameter gives its default
        f, _t = _init(k)
        if f is None:
            continue
        a = f.args
        names = [x.arg for x in a.args + a.kwonlyargs]
        defaults = dict(zip([x.arg for x in a.args][len(a.args) - len(a.defaults):], a.defaults))
        defaults.update({x.arg: d for x, d in zip(a.kwonlyargs, a.kw_defaults) if d is not None})
        if "introducer" in names:
            d = defaults.get("introducer")
            if isinstance(d, ast.Constant) and d.value is True:
                return True
            break
    for k in _mro(name):
        if k == "Animation":
            break
        f, t = _init(k)
        if f is not None and "introducer=True" in (ast.get_source_segment(t, f) or ""):
            return True
    return False


INTRO = {k for k in ANIM if _intro(k)}
GROUPS = {"AnimationGroup", "LaggedStart", "Succession", "LaggedStartMap"}
MORPHS = {"Transform", "ReplacementTransform", "TransformFromCopy", "FadeTransform", "FadeTransformPieces",
          "TransformMatchingShapes", "TransformMatchingTex", "ClockwiseTransform", "CounterclockwiseTransform",
          "MoveToTarget", "CyclicReplace", "Swap"}
GROUP_CTORS = {"VGroup", "Group", "VDict"}
# animations that do not write their first argument: Wait; the ones that draw a new mobject at or around it
NONWRITE = {"Wait", "Flash", "FocusOn", "Circumscribe", "Broadcast"}


def name_of(e):
    if isinstance(e, ast.Name):
        return e.id
    if isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self":
        return "self." + e.attr
    return None


def fname(call):
    f = call.func
    return f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None


def kw(call, name):
    return next((k.value for k in call.keywords if k.arg == name), None)


def subject(e):
    """(base name, index text or None) of an animated operand: x, self.x, x[i] (any depth: the outer base)."""
    if isinstance(e, ast.Subscript):
        b = e.value
        while isinstance(b, ast.Subscript):
            b = b.value
        nm = name_of(b)
        return (nm, ast.unparse(e)[len(ast.unparse(b)):]) if nm else None  # the whole index chain, e.g. [0][1]
    nm = name_of(e)
    return (nm, None) if nm else None


def animate_of(e):
    """(subject, '.animate.<first method>') for `x.animate.m(...)...`, else None."""
    chain, cur = [], e
    while isinstance(cur, (ast.Call, ast.Attribute)):
        if isinstance(cur, ast.Attribute):
            if cur.attr == "animate":
                s = subject(cur.value)
                return (s, ".animate" + ("." + chain[-1] if chain else "")) if s else None
            chain.append(cur.attr)
            cur = cur.value
        else:
            cur = cur.func
    return None


def leaves(e, out, wraps=()):
    """Flatten a play argument into (call, label, subject, wrappers) leaf writers."""
    if not isinstance(e, ast.Call):
        return
    rf = ("rate_func",) if kw(e, "rate_func") is not None else ()
    a = animate_of(e)
    if a is not None:
        out.append((e, a[1], a[0], wraps + rf))
        return
    nm = fname(e)
    if nm == "ChangeSpeed" and e.args:
        return leaves(e.args[0], out, wraps + ("ChangeSpeed",) + rf)
    if nm in GROUPS and nm != "LaggedStartMap":
        for x in e.args:
            v = x.value if isinstance(x, ast.Starred) else x
            if isinstance(v, (ast.ListComp, ast.GeneratorExp)):
                continue  # a comprehension's writers are not named statically
            leaves(v, out, wraps + (nm,) + rf)
        return
    if nm in ANIM and nm not in NONWRITE and e.args:
        arg = e.args[1] if nm in ("TransformFromCopy",) and len(e.args) > 1 else e.args[0]
        s = subject(arg)
        if s:
            out.append((e, nm, s, wraps + rf))


SCENE = {"self", "scene"}


def is_self_call(n, attr):
    return isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == attr and \
        isinstance(n.func.value, ast.Name) and n.func.value.id in SCENE


def bound_lines(fn):
    out = C.defaultdict(list)
    for n in ast.walk(fn):
        tg = []
        if isinstance(n, ast.Assign):
            tg = n.targets
        elif isinstance(n, (ast.AugAssign, ast.AnnAssign)):
            tg = [n.target]
        elif isinstance(n, (ast.For, ast.comprehension)):
            tg = [n.target]
        for t in tg:
            for x in ast.walk(t):
                nm = name_of(x)
                if nm:
                    out[nm].append(getattr(n, "lineno", getattr(t, "lineno", 0)))
    return out


def members_of(fn):
    """group name -> the names it was built from (g = VGroup(a, b, ...); g.add(a); g += a), one level."""
    out = C.defaultdict(set)
    for n in ast.walk(fn):
        if isinstance(n, ast.Assign) and len(n.targets) == 1 and isinstance(n.value, ast.Call) and \
                fname(n.value) in GROUP_CTORS:
            g = name_of(n.targets[0])
            if g:
                for x in n.value.args:
                    v = x.value if isinstance(x, ast.Starred) else x
                    if name_of(v):
                        out[g].add(name_of(v))
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "add" and \
                name_of(n.func.value) and name_of(n.func.value) not in SCENE:
            for x in n.args:
                if name_of(x):
                    out[name_of(n.func.value)].add(name_of(x))
    return out


def closure(mem, g, seen=()):
    out = set()
    for m in mem.get(g, ()):
        if m not in seen:
            out |= {m} | closure(mem, m, seen + (g,))
    return out


def _levels(i):
    e = ast.parse("_" + i, mode="eval").body
    out = []
    while isinstance(e, ast.Subscript):
        out.append(e.slice)
        e = e.value
    return out[::-1]


def _const(n):
    if isinstance(n, ast.Constant) and isinstance(n.value, (int, str)) and not isinstance(n.value, bool):
        return n.value
    if isinstance(n, ast.UnaryOp) and isinstance(n.op, ast.USub) and isinstance(n.operand, ast.Constant) and \
            isinstance(n.operand.value, int):
        return -n.operand.value
    return None


def _elem(n):
    """('rng', lo, hi) for a non-negative constant index or step-free slice; ('key', v); ('off', base, c); else None."""
    c = _const(n)
    if isinstance(c, str):
        return ("key", c)
    if isinstance(c, int):
        return ("rng", c, c + 1) if c >= 0 else None
    if isinstance(n, ast.Slice) and n.step is None:
        lo = 0 if n.lower is None else _const(n.lower)
        hi = float("inf") if n.upper is None else _const(n.upper)
        if isinstance(lo, int) and isinstance(hi, (int, float)) and not isinstance(hi, str) and lo >= 0 and hi >= 0:
            return ("rng", lo, hi)
        return None
    if isinstance(n, ast.Name):
        return ("off", n.id, 0)
    if isinstance(n, ast.BinOp) and isinstance(n.left, ast.Name) and isinstance(n.op, (ast.Add, ast.Sub)) and \
            isinstance(_const(n.right), int):
        return ("off", n.left.id, _const(n.right) * (1 if isinstance(n.op, ast.Add) else -1))
    return None


def _rel(a, b):
    """same / disjoint / contains / partial / unknown for one index level."""
    if ast.unparse(a) == ast.unparse(b):
        return "same"
    x, y = _elem(a), _elem(b)
    if x is None or y is None or x[0] != y[0]:
        return "unknown"
    if x[0] == "key":
        return "disjoint"
    if x[0] == "off":
        return "disjoint" if x[1] == y[1] else "unknown"
    (lo1, hi1), (lo2, hi2) = x[1:], y[1:]
    if (lo1, hi1) == (lo2, hi2):
        return "same"
    if hi1 <= lo2 or hi2 <= lo1:
        return "disjoint"
    if (lo1 <= lo2 and hi2 <= hi1) or (lo2 <= lo1 and hi1 <= hi2):
        return "contains"
    return "partial"


def overlap(s1, s2, mem):
    (b1, i1), (b2, i2) = s1, s2
    if b1 == b2:
        if i1 is None and i2 is None:
            return "same object"
        if i1 is None or i2 is None:
            return "group and member"
        l1, l2 = _levels(i1), _levels(i2)
        for a, b in zip(l1, l2):
            r = _rel(a, b)
            if r == "same":
                continue
            return {"disjoint": None, "contains": "group and member", "partial": "overlapping families",
                    "unknown": "parts of one group"}[r]
        return "same object" if len(l1) == len(l2) else "group and member"
    if i1 is None and i2 is None:
        c1, c2 = closure(mem, b1), closure(mem, b2)
        if b2 in c1 or b1 in c2:
            return "group and member"
        if c1 & c2:
            return "overlapping families"
        return None
    if i1 is not None and i2 is None and b1 in closure(mem, b2):  # g[i] written beside a group holding g
        return "group and member"
    if i2 is not None and i1 is None and b2 in closure(mem, b1):
        return "group and member"
    return None


def form(l1, l2):
    an = [x for x in (l1, l2) if x.startswith(".animate")]
    if len(an) == 2:
        return "two .animate"
    if an and any(x.startswith("Fade") for x in (l1, l2)):
        return ".animate with a Fade"
    if {l1, l2} == {"Write", "FadeIn"}:
        return "Write with FadeIn"
    return "other"


def scan(fn):
    global SCENE
    a0 = fn.args.args[0].arg if fn.args.args else None
    SCENE = {"self", "scene"} | ({a0} if a0 and a0 != "self" and a0 in ("scene", "s", "sc", "self_") else set())
    nodes = sorted((n for n in ast.walk(fn) if isinstance(n, ast.Call)), key=lambda n: (n.lineno, n.col_offset))
    plays = [n for n in nodes if is_self_call(n, "play")]
    binds, mem = bound_lines(fn), members_of(fn)
    hits = []
    for p in plays:  # A (O12's)
        for a in ast.walk(p):
            if isinstance(a, ast.Call) and fname(a) == "ReplacementTransform" and len(a.args) >= 2:
                s = name_of(a.args[0])
                if not s:
                    continue
                for q in nodes:
                    if q.lineno <= p.lineno:
                        continue
                    if any(p.lineno < b <= q.lineno for b in binds.get(s, ())):
                        break
                    kind = None
                    if is_self_call(q, "play"):
                        for b in ast.walk(q):
                            if isinstance(b, ast.Call) and fname(b) in MORPHS and any(name_of(x) == s for x in b.args[:2]):
                                kind = "A-morph"
                                break
                        if kind is None and any(name_of(x) == s for x in ast.walk(ast.Tuple(elts=q.args, ctx=ast.Load()))):
                            kind = "A-play"
                    elif is_self_call(q, "add") and any(name_of(x) == s for x in q.args):
                        kind = "A-add"
                    if kind:
                        hits.append({"shape": kind, "line": p.lineno, "what": f"{s} replaced at {p.lineno}, used at {q.lineno}"})
                        break
    for p in plays:  # S
        L = []
        play_rf = ("rate_func",) if kw(p, "rate_func") is not None else ()
        for x in p.args:
            leaves(x, L)
        for i in range(len(L)):
            for j in range(i + 1, len(L)):
                (c1, l1, s1, w1), (c2, l2, s2, w2) = L[i], L[j]
                ov = overlap(s1, s2, mem)
                if ov is None:
                    continue
                wr = sorted(set(w1) | set(w2) | set(play_rf))
                hits.append({"shape": "S", "line": p.lineno, "w1": l1, "w2": l2, "overlap": ov, "wrappers": wr,
                             "form": form(l1, l2),
                             "what": f"{l1}({s1[0]}{'' if s1[1] is None else '[' + s1[1] + ']'}) then "
                                     f"{l2}({s2[0]}{'' if s2[1] is None else '[' + s2[1] + ']'})"})
    return hits


# -- the population (glyphs_all.py's enumeration, verbatim in effect)
def bname(b):
    return b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else None


names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", open(os.path.join(REFROOT, "INDEX.md")).read(), re.M)))
entries = []
for v in names:
    sd = os.path.join(REFROOT, v, "source")
    if not os.path.isdir(sd):
        continue
    for dp, dns, fns in os.walk(sd, followlinks=True):
        dns.sort()
        if "media" in os.path.relpath(dp, sd).split(os.sep):
            continue
        for fn in sorted(fns):
            if not fn.endswith(".py"):
                continue
            p = os.path.join(dp, fn)
            u = os.path.relpath(p, sd)
            try:
                text = open(p, errors="replace").read()
                tree = ast.parse(text)
            except Exception:  # noqa: BLE001
                continue
            cls = {n.name: n for n in ast.walk(tree) if isinstance(n, ast.ClassDef)}

            def chain(n, seen=()):
                out = [n]
                for b in n.bases:
                    nm = bname(b)
                    if nm in cls and nm not in seen and cls[nm] is not n:
                        out += chain(cls[nm], seen + (n.name,))
                return out
            for n in cls.values():
                ch = chain(n)
                if not any(isinstance(f, (ast.FunctionDef, ast.AsyncFunctionDef)) and f.name == "construct"
                           for c in ch for f in c.body):
                    continue
                h = hashlib.sha256(re.sub(r"\s+", " ", ast.get_source_segment(text, n) or "").strip().encode()).hexdigest()
                entries.append(((v, u, n.name), h))
par = {e[0]: e[0] for e in entries}


def find(x):
    while par[x] != x:
        par[x] = par[par[x]]
        x = par[x]
    return x


by_src, by_vs = C.defaultdict(list), C.defaultdict(list)
for k, h in entries:
    by_src[h].append(k)
    by_vs[(k[0], k[2])].append(k)
for g in by_src.values():
    for a in g[1:]:
        par[find(a)] = find(g[0])
pk = lambda u: "patch/" in u or "repair/" in u  # noqa: E731
for g in by_vs.values():
    for a in g:
        for b in g:
            if a < b and (pk(a[1]) != pk(b[1])):
                par[find(a)] = find(b)
root = {"|".join(k): "|".join(find(k)) for k, _ in entries}

rows = []
for k, _h in entries:
    key = "|".join(k)
    video, unit, scene = k
    src = os.path.join(REFROOT, video, "source")
    m = mod_for(os.path.join(src, unit), src)
    if m.tree is None:
        continue
    chainf = class_chain(m, scene)
    fns = [(mm, n) for mm, c in chainf for n in c.body if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))]
    seen, todo = {id(n) for _, n in fns}, list(fns)
    while todo:
        mm, fn = todo.pop()
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and isinstance(n.func, ast.Name):
                r = resolve_name(mm, n.func.id)
                if r and not isinstance(r[1], ast.ClassDef) and id(r[1]) not in seen:
                    seen.add(id(r[1]))
                    fns.append(r)
                    todo.append(r)
    for mm, fn in fns:
        for h in scan(fn):
            rows.append({"scene": key, "file": os.path.relpath(mm.path, REFROOT), "function": fn.name, **h})

with open(os.path.join(OUTDIR, "sa_all.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")


def fmt(rs):
    sc = {r["scene"] for r in rs}
    return f"{len({root[s] for s in sc})} [{len(sc)}]"


def ex(rs, n=2):
    seen, out = set(), []
    for r in rs:
        if root[r["scene"]] in seen:
            continue
        seen.add(root[r["scene"]])
        out.append(f"`{r['file']}:{r['line']}` {r['scene'].split('|')[2]}")
        if len(out) == n:
            break
    return "; ".join(out)


S = [r for r in rows if r["shape"] == "S"]
comps = {find(k) for k, _ in entries}
L = ["# Shapes S and A over the whole owner set (a static shape match, not a run)", "",
     f"Population: {len(comps)} distinct scenes [{len(entries)} entries]. Counts are scenes, distinct [entries]. "
     f"Introducers read statically from the pinned release's source: {', '.join(sorted(INTRO))}.", "",
     "## S: two writers of one object or overlapping families in one play", "",
     f"All: {fmt(S)} scenes, {len(S)} writer pairs.", "", "By form and overlap:", "",
     "| form | same object | group and member | overlapping families | parts of one group | any |",
     "|---|---|---|---|---|---|"]
OV = ["same object", "group and member", "overlapping families", "parts of one group"]
for fm in (".animate with a Fade", "Write with FadeIn", "two .animate", "other"):
    rf = [r for r in S if r["form"] == fm]
    L.append(f"| {fm} | " + " | ".join(fmt([r for r in rf if r["overlap"] == o]) for o in OV) + f" | {fmt(rf)} |")
L.append("| any | " + " | ".join(fmt([r for r in S if r["overlap"] == o]) for o in OV) + f" | {fmt(S)} |")
L += ["", "Writer pairs (writer 1 before writer 2 in the play's arguments; wrappers above either writer):", "",
      "| writer 1 | writer 2 | overlap | wrappers | scenes | examples |", "|---|---|---|---|---|---|"]
grp = C.defaultdict(list)
for r in S:
    grp[(r["w1"], r["w2"], r["overlap"], ", ".join(r["wrappers"]) or "none")].append(r)
for k, rs in sorted(grp.items(), key=lambda kv: (-len({root[r['scene']] for r in kv[1]}), kv[0])):
    L.append(f"| `{k[0]}` | `{k[1]}` | {k[2]} | {k[3]} | {fmt(rs)} | {ex(rs)} |")
A = [r for r in rows if r["shape"].startswith("A-")]
L += ["", "## A: reuse after replacement (O12's match)", "", "| kind | scenes | sites | examples |", "|---|---|---|---|"]
for k in ("A-morph", "A-play", "A-add"):
    rs = [r for r in A if r["shape"] == k]
    L.append(f"| {k} | {fmt(rs)} | {len(rs)} | {ex(rs, 4)} |")
L.append(f"| any | {fmt(A)} | {len(A)} | |")
open(os.path.join(OUTDIR, "sa_all.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L[:40]))
