"""A following number animated by a copying play, over the whole owner set (K1 for C3 V10, 2026-12-16): see fn_all.md
Population and walk: sa_all.py's. Leaves: sa_all.py's `leaves`.

    python3 fn_all.py REFROOT REDRAW.py MANIM_PKG_DIR OUTDIR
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


def overlap(s1, s2, mem):
    (b1, i1), (b2, i2) = s1, s2
    if b1 == b2:
        if i1 is None and i2 is None:
            return "same object"
        if i1 is None or i2 is None:
            return "group and member"
        lit = lambda i: re.fullmatch(r"(\[-?\d+\])+", i) is not None  # noqa: E731
        if i1 == i2:
            return "same object"
        if lit(i1) and lit(i2):
            return "group and member" if i1.startswith(i2) or i2.startswith(i1) else None
        return "parts of one group"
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


FOLLOW_CTORS = {"DecimalNumber", "Variable", "Integer"}
COPYING = {"FadeIn", "FadeOut", "Write", "Indicate", "Transform", "ReplacementTransform", "TransformFromCopy",
           "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes", "TransformMatchingTex",
           "ClockwiseTransform", "CounterclockwiseTransform", "MoveToTarget"}
# What DecimalNumber.set_value (CE 0.20.1, mobject/text/numbers.py) writes: it rebuilds the glyphs (points), keeps the
# current size (font_size is read from the current height) and the fixed edge's point, matches each new glyph's style to
# the old glyph's, then init_colors(): set_fill/set_stroke with the parent's *current* colour (fill_color is a property
# over the rgbas) but the *stored* fill_opacity/stroke_opacity attributes, which interpolate_color does not touch.
# So it carries position, size, stroke width and a whole-object colour, and rewrites glyph points and opacity.
# .animate methods that change opacity (or may: fill, stroke and style setters, become) change a channel it writes;
# position, size and whole-object colour methods do not.
OPACITY = {"set_opacity", "fade", "fade_to", "set_fill", "set_stroke", "set_style", "set_background_stroke",
           "become", "match_style", "set_sheen", "set_fill_opacity", "set_stroke_opacity"}


def _ctor_base(e):
    """DecimalNumber / Variable / Integer at the base of a call chain (`DecimalNumber(0).scale(2).add_updater(...)`)."""
    while isinstance(e, ast.Call) and isinstance(e.func, ast.Attribute):
        e = e.func.value
    return fname(e) if isinstance(e, ast.Call) and fname(e) in FOLLOW_CTORS else None


def _reads_tracker(fnode, local):
    """The tracker T whose `T.get_value()` feeds a `.set_value(...)` in fnode (a lambda or a def), else None."""
    for n in ast.walk(fnode):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "set_value" and n.args:
            for m in ast.walk(n.args[0]):
                if isinstance(m, ast.Call) and isinstance(m.func, ast.Attribute) and m.func.attr == "get_value":
                    t = name_of(m.func.value) or ast.unparse(m.func.value)
                    a = re.sub(r"\s", "", ast.unparse(n.args[0]))
                    core = re.sub(r"^((int|round|float)\()*", "", a)
                    form = "direct" if re.fullmatch(re.escape(re.sub(r"\s", "", t)) + r"\.get_value\(\)\)*", core) \
                        else "derived"
                    return (t, form)
    return None


def scan(fn):
    global SCENE
    a0 = fn.args.args[0].arg if fn.args.args else None
    SCENE = {"self", "scene"} | ({a0} if a0 and a0 != "self" and a0 in ("scene", "s", "sc", "self_") else set())
    defs = {n.name: n for n in ast.walk(fn) if isinstance(n, ast.FunctionDef)}
    kinds = {}
    for n in ast.walk(fn):
        if isinstance(n, ast.Assign) and len(n.targets) == 1 and name_of(n.targets[0]):
            b = _ctor_base(n.value)
            if b:
                kinds[name_of(n.targets[0])] = b
    follows = {}  # number name -> ((tracker, form), first line, ctor)
    adds = C.defaultdict(list)

    def upd(call):
        if not call.args:
            return None
        f = call.args[0]
        if isinstance(f, ast.Lambda):
            return _reads_tracker(f, None)
        if isinstance(f, ast.Name) and f.id in defs:
            return _reads_tracker(defs[f.id], None)
        return None
    for n in ast.walk(fn):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "add_updater":
            recv = n.func.value
            nm = name_of(recv)
            t = upd(n)
            if t is None:
                continue
            if nm and nm in kinds:
                follows.setdefault(nm, (t, n.lineno, kinds[nm]))
                adds[nm].append(n.lineno)
            elif _ctor_base(recv):  # x = DecimalNumber(...).add_updater(...)
                for a in ast.walk(fn):
                    if isinstance(a, ast.Assign) and len(a.targets) == 1 and name_of(a.targets[0]) and \
                            any(x is n for x in ast.walk(a.value)):
                        follows.setdefault(name_of(a.targets[0]), (t, n.lineno, _ctor_base(recv)))
                        adds[name_of(a.targets[0])].append(n.lineno)
    if not follows:
        return []
    clears = C.defaultdict(list)  # x.clear_updaters() / x.remove_updater(...) / x.suspend_updating() end a follow
    for n in ast.walk(fn):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and \
                n.func.attr in ("clear_updaters", "remove_updater", "suspend_updating") and name_of(n.func.value):
            clears[name_of(n.func.value)].append(n.lineno)

    def live(num, line):
        a = max((x for x in adds[num] if x < line), default=None)
        return a is not None and a > max((x for x in clears[num] if x < line), default=-1)
    mem = members_of(fn)
    hits = []
    for p in (n for n in ast.walk(fn) if is_self_call(n, "play")):
        L = []
        for x in p.args:
            leaves(x, L)
        for num, ((trk, form), uline, ctor) in follows.items():
            if not live(num, p.lineno):
                continue
            for c, lab, (base, idx), wr in L:
                direct = base == num and idx is None
                ingroup = idx is None and num in closure(mem, base)
                if not (direct or ingroup):
                    continue
                cls = lab.split(".")[0] if not lab.startswith(".animate") else ".animate"
                if cls != ".animate" and lab not in COPYING:
                    continue
                if lab.startswith(".animate"):
                    meth = lab.split(".")[2] if lab.count(".") >= 2 else ""
                    ch = meth in OPACITY
                elif lab == "Indicate":
                    ch = False  # its target is a copy scaled and recoloured whole: size and colour set_value carries
                else:
                    ch = True  # fades (opacity), Write (partial points), the Transform family (points)
                moves = False
                for q in ast.walk(ast.Tuple(elts=p.args, ctx=ast.Load())):
                    if isinstance(q, ast.Attribute) and q.attr == "animate" and \
                            (name_of(q.value) or ast.unparse(q.value)) == trk:
                        moves = True
                    if isinstance(q, ast.Call) and isinstance(q.func, ast.Attribute) and \
                            q.func.attr in ("set_value", "increment_value") and \
                            (name_of(q.func.value) or ast.unparse(q.func.value)) == trk:
                        moves = True
                hits.append({"shape": "follow", "line": p.lineno, "number": num, "ctor": ctor, "tracker": trk, "form": form,
                             "updater_line": uline, "anim": lab, "via": "direct" if direct else f"group {base}",
                             "changes_channel": ch, "tracker_moves": moves, "wrappers": list(wr)})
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

with open(os.path.join(OUTDIR, "fn_all.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")


def fmt(rs):
    sc = {r["scene"] for r in rs}
    return f"{len({root[s] for s in sc})} [{len(sc)}]"


F = [r for r in rows if r["shape"] == "follow"]
comps = {find(k) for k, _ in entries}
L = ["# A following number animated by a copying play, over the whole owner set (a static shape match, not a run)", "",
     f"Population: {len(comps)} distinct scenes [{len(entries)} entries]. Counts are scenes, distinct [entries].", "",
     "A match: a DecimalNumber, Integer or Variable x with `x.add_updater(f)`, f (a lambda or a def) calling "
     "`.set_value(...)` of an expression of `T.get_value()` (direct: `T.get_value()` alone or under int/round/float; "
     "derived: any other expression), and a later play of the same function, with no `x.clear_updaters()`, "
     "`x.remove_updater(...)` or `x.suspend_updating()` between them in source order, whose leaf animation (through "
     "groups) is FadeIn, FadeOut, Write, Indicate, `.animate` or the Transform family on x, or on a group built from "
     "x.", "",
     "(i) the play changes a channel the follow writes. In the pinned release, set_value rebuilds the glyphs, keeps "
     "the current size (font_size is read from the height) and the fixed edge's point, and ends in init_colors(), "
     "which re-applies the parent's current colour but the stored fill_opacity/stroke_opacity attributes (which "
     "animations' interpolate_color does not touch). So it rewrites points and opacity and carries position, size "
     "and whole-object colour. Changed: any fade (opacity), Write (partial points), the Transform family (points), "
     "`.animate` with an opacity, fill, stroke or style setter or become (" + ", ".join(sorted(OPACITY)) + "). Kept: "
     "Indicate (a copy scaled and recoloured whole) and any other `.animate` (position, size, set_color).",
     "(ii) the tracker T moves in that play: `T.animate...` or a `T.set_value`/`T.increment_value` call among its "
     "arguments.", "",
     f"All matches: {fmt(F)} scenes, {len(F)} sites.", "",
     "| | (ii) tracker moves | (ii) tracker still |", "|---|---|---|",
     f"| (i) channel changed | {fmt([r for r in F if r['changes_channel'] and r['tracker_moves']])} | "
     f"{fmt([r for r in F if r['changes_channel'] and not r['tracker_moves']])} |",
     f"| (i) channel kept | {fmt([r for r in F if not r['changes_channel'] and r['tracker_moves']])} | "
     f"{fmt([r for r in F if not r['changes_channel'] and not r['tracker_moves']])} |", "",
     "By form: " + "; ".join(f"{fm} {fmt([r for r in F if r['form'] == fm])} scenes, "
                             f"{sum(1 for r in F if r['form'] == fm)} sites" for fm in ("direct", "derived")), "",
     "Direct form only:", "", "| | (ii) tracker moves | (ii) tracker still |", "|---|---|---|",
     f"| (i) channel changed | {fmt([r for r in F if r['form'] == 'direct' and r['changes_channel'] and r['tracker_moves']])} | "
     f"{fmt([r for r in F if r['form'] == 'direct' and r['changes_channel'] and not r['tracker_moves']])} |",
     f"| (i) channel kept | {fmt([r for r in F if r['form'] == 'direct' and not r['changes_channel'] and r['tracker_moves']])} | "
     f"{fmt([r for r in F if r['form'] == 'direct' and not r['changes_channel'] and not r['tracker_moves']])} |", "",
     "By animation: " + "; ".join(f"{a} {fmt([r for r in F if r['anim'] == a])}"
                                  for a in sorted({r['anim'] for r in F})), "",
     "Neither (i) nor (ii) (every site):", ""]
for r in sorted((r for r in F if not r["changes_channel"] and not r["tracker_moves"]), key=lambda r: (r["scene"], r["line"])):
    v, u, c = r["scene"].split("|")
    L.append(f"- {v} `{u}` {c}, line {r['line']}: {r['anim']} on {r['number']} ({r['via']}), tracker {r['tracker']}, "
             f"{r['form']}")
L += ["", "Tracker moves (every site):", ""]
for r in sorted((r for r in F if r["tracker_moves"]), key=lambda r: (r["scene"], r["line"])):
    v, u, c = r["scene"].split("|")
    L.append(f"- {v} `{u}` {c}, line {r['line']}: {r['anim']} on {r['number']} ({r['via']}), tracker {r['tracker']}, "
             f"{r['form']}")
open(os.path.join(OUTDIR, "fn_all.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
