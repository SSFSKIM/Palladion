"""AD15's public forms and V5's two unmeasured shapes in the owner's scenes (S4 for V10, V12 and V5, 2026-12-16):
a static shape match, nothing of the owner's is run (`import manim` only, for the Transform family and its signatures).

Populations (glyphs_all.py's enumeration, taken verbatim):
  whole owner set  every class defining construct in every .py under each INDEX.md video's source/ (media/ skipped);
                   distinct scenes the union of copies rules (i) identical class source after whitespace normalising,
                   (ii) same video and class name with one file under patch/ or repair/;
  P1 core          the 557 updater-scene files of P1's census (scenes.json "default"), distinct by copies.json.
A distinct scene matches when any of its copies does. Each scene is read through the functions its class can reach:
the class chain's methods and the author helpers they call by name (transitively, into sibling modules).

Job A (AD15): calls of MoveToTarget, Restore, .generate_target, .save_state, `.animate.become`, `.animate(...)` with
arguments; on every Transform-family call (every manim.Transform subclass of the pinned release, TransformMatchingTex /
TransformMatchingShapes, and author subclasses of either) the arguments path_arc, path_func, path_arc_axis,
path_arc_centers, replace_mobject_with_target_in_scene, introducer, reverse_rate_function, suspend_mobject_updating,
by keyword or by position (the pinned class's own signature), and target_mobject absent or None.

Job B (V5): a follow is an updater-form attachment: `x.add_updater(f)`, `x.always.m(...)`, `x = always_redraw(f)`,
`f_always(x.m, ...)` (and manimlib's `always(x.m, ...)`, kept apart). Its reads are the names its callable reads.
  B1  PhaseFlow(f, X) where X follows, or X is a group holding a follower (or X[i] follows).
  B2  a morph T(a, b) (a Transform-family call with a target, or MoveToTarget(a)) where a or b follows (directly or as
      a group holding a follower); B2+ when, in addition, something the follow reads moves during that morph's play:
      it is animated in the same play (directly, `.animate`, or through a group holding it), it has a follow of its
      own, or it is the morph's own source.

    <pinned venv>/bin/python -I forms.py REFROOT scenes.json copies.json redraw.py OUTDIR
"""
import ast
import collections as C
import hashlib
import inspect
import json
import math
import os
import re
import sys

REFROOT, SCENES, COPIES, REDRAW, OUTDIR = sys.argv[1:6]
os.makedirs(OUTDIR, exist_ok=True)
ns = {"__name__": "redraw"}
for n in ast.parse(open(REDRAW).read()).body:  # redraw.py's module walk, as glyphs_all.py loads it
    if isinstance(n, ast.Assign) and any(getattr(t, "id", None) == "scenes" for t in n.targets):
        break
    if isinstance(n, ast.Assign) and "argv" in ast.unparse(n.value) or isinstance(n, ast.Expr) and "makedirs" in ast.unparse(n):
        continue
    exec(compile(ast.Module([n], []), "redraw.py", "exec"), ns)
manim = ns["manim"]
mod_for, resolve_name, class_chain, local_def, method = (ns[k] for k in (
    "mod_for", "resolve_name", "class_chain", "local_def", "method"))

# ---------------------------------------------------------------------------------------------------- the family
FAM = {k: o for k, o in vars(manim).items() if isinstance(o, type) and issubclass(o, manim.Transform)}
MATCHING = {k: o for k, o in vars(manim).items() if isinstance(o, type) and k in ("TransformMatchingTex",
                                                                                   "TransformMatchingShapes")}
ALLFAM = {**FAM, **MATCHING}
ARGS = ("path_arc", "path_func", "path_arc_axis", "path_arc_centers", "replace_mobject_with_target_in_scene",
        "introducer", "reverse_rate_function", "suspend_mobject_updating")
_E = inspect.Parameter.empty


def sig_params(cls):
    """(positional parameter names after self, defaults by name) of cls.__init__, falling back through Transform and
    Animation for names the class passes on in **kwargs."""
    pos, dflt, star = [], {}, False
    for p in list(inspect.signature(cls.__init__).parameters.values())[1:]:
        if p.kind == p.VAR_POSITIONAL:
            star = True
        elif p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD) and not star:
            pos.append(p.name)
        if p.default is not _E:
            dflt.setdefault(p.name, p.default)
    for base in (manim.Transform, manim.Animation):
        for p in list(inspect.signature(base.__init__).parameters.values())[1:]:
            if p.default is not _E:
                dflt.setdefault(p.name, p.default)
    return pos, dflt, star


SIG = {k: sig_params(o) for k, o in ALLFAM.items()}
FORCED = {"ReplacementTransform": {"replace_mobject_with_target_in_scene": True}}  # set by the class itself
NUM = {"PI": math.pi, "TAU": math.tau, "DEGREES": math.pi / 180, "pi": math.pi, "tau": math.tau, "PI_2": math.pi / 2}


def num(e):
    """A number when e is a constant expression over PI/TAU/DEGREES/np.pi/math.pi, else None."""
    try:
        for x in ast.walk(e):
            if isinstance(x, ast.Name) and x.id not in NUM and x.id not in ("np", "math", "numpy"):
                return None
            if not isinstance(x, (ast.Expression, ast.BinOp, ast.UnaryOp, ast.Constant, ast.Name, ast.Attribute,
                                  ast.Load, ast.operator, ast.unaryop)):
                return None
            if isinstance(x, ast.Attribute) and x.attr not in ("pi", "tau"):
                return None
        v = eval(compile(ast.Expression(e), "<arg>", "eval"), {"__builtins__": {}, "np": math, "math": math,
                                                                "numpy": math, **NUM})
        return float(v) if isinstance(v, (int, float)) and not isinstance(v, bool) else None
    except Exception:  # noqa: BLE001
        return None


def is_default(name, e, cls):
    """True / False / None (cannot tell) for an argument's expression against the class's effective default."""
    d = FORCED.get(cls, {}).get(name, SIG[cls][1].get(name, _E) if cls in SIG else _E)
    if d is _E:
        return None
    if name == "path_func":
        return isinstance(e, ast.Constant) and e.value is None or ast.unparse(e).replace(" ", "") in (
            "straight_path()", "path_along_arc(0)", "utils.paths.straight_path()", "paths.straight_path()")
    if name == "path_arc_axis":
        return ast.unparse(e).replace(" ", "") in ("OUT", "np.array([0,0,1])", "[0,0,1]", "np.array([0.,0.,1.])") or None
    if d is None:
        return isinstance(e, ast.Constant) and e.value is None
    if isinstance(e, ast.Constant) and (isinstance(d, (bool, type(None))) or isinstance(e.value, (bool, type(None)))):
        return e.value is d or e.value == d and type(e.value) is type(d)
    if name in ("path_arc",):
        v = num(e)
        return None if v is None else abs(v - float(d)) < 1e-12
    return None


def path_func_group(e):
    if isinstance(e, ast.Call):
        f = e.func
        return (f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else "call") + "(...)"
    if isinstance(e, ast.Lambda):
        return "lambda"
    if isinstance(e, ast.Name):
        return e.id
    if isinstance(e, ast.Attribute):
        return ast.unparse(e)
    return type(e).__name__


# --------------------------------------------------------------------------------------------------- name helpers
STYLE = ns["STYLE"] | {"copy", "deepcopy"}


def nm(e):
    if isinstance(e, ast.Name):
        return e.id
    if isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self":
        return "self." + e.attr
    return None


def base(e):
    """(name, part) of an operand: style chains and .copy() stripped; x[i] is a part of x."""
    while isinstance(e, ast.Call) and isinstance(e.func, ast.Attribute) and e.func.attr in STYLE:
        e = e.func.value
    if isinstance(e, ast.Subscript):
        b = e.value
        while isinstance(b, ast.Subscript):
            b = b.value
        return nm(b), True
    return nm(e), False


def callee(n):
    f = n.func
    return f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None


def names_read(node, exclude=()):
    out = set()
    for x in ast.walk(node):
        if isinstance(x, ast.Name) and isinstance(x.ctx, ast.Load) or isinstance(x, ast.Attribute):
            s = nm(x)
            if s and s not in exclude and s != "self":
                out.add(s)
    return out


def callable_reads(e, fn, mm, chain):
    """Names a follow's callable reads (its parameters excluded)."""
    if isinstance(e, ast.Lambda):
        return names_read(e.body, ns["params"](e)), "lambda"
    d = None
    if isinstance(e, ast.Name):
        d = local_def(fn, e.id)
        if d is None:
            r = resolve_name(mm, e.id)
            d = r[1] if r and not isinstance(r[1], ast.ClassDef) else None
    elif isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self":
        r = method(chain, e.attr)
        d = r[1] if r else None
    elif isinstance(e, ast.Call):
        return names_read(e), "call"
    if d is None:
        return set(), "unresolved"
    body = d.body if isinstance(d, ast.Lambda) else ast.Module(d.body, [])
    return names_read(body, ns["params"](d) | {x.id for x in ast.walk(body) if isinstance(x, ast.Name)
                                                   and isinstance(x.ctx, ast.Store)}), "def"


def parents(n):
    p = getattr(n, "_parent", None)
    while p is not None:
        yield p
        p = getattr(p, "_parent", None)


# ----------------------------------------------------------------------------------------------------- the scan
def where(mm, src, n):
    return {"file": os.path.relpath(mm.path, src), "line": n.lineno}


def scan_scene(key):
    video, unit, scene = key.split("|")
    src = os.path.join(REFROOT, video, "source")
    m = mod_for(os.path.join(src, unit), src)
    if m.tree is None:
        return None
    chain = class_chain(m, scene)
    fns = [(mm, n) for mm, c in chain for n in c.body if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))]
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
    rows = []

    def row(kind, mm, n, **kw):
        rows.append({"scene": key, "kind": kind, **where(mm, src, n), **kw})

    # author subclasses of the family
    def fam_of(mm, n):
        c = callee(n)
        if c in ALLFAM:
            return c, None
        if isinstance(n.func, ast.Name) and c and c[:1].isupper():
            r = resolve_name(mm, c)
            if r and isinstance(r[1], ast.ClassDef):
                for mm2, cd in class_chain(r[0], c):
                    for b in cd.bases:
                        bn = b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else None
                        if bn in ALLFAM:
                            return bn, c
        return None, None

    # -- follows (Job B), scoped: a local name to its function, a self.* name to the whole scene
    follows = []
    for mm, fn in fns:
        for n in ast.walk(fn):
            if not isinstance(n, ast.Call):
                continue
            f, c = n.func, callee(n)
            ent = None
            if c == "add_updater" and isinstance(f, ast.Attribute) and n.args:
                (x, part), (rd, how) = base(f.value), callable_reads(n.args[0], fn, mm, chain)
                ent = (x, part, "add_updater", rd, how)
            elif isinstance(f, ast.Attribute) and isinstance(f.value, ast.Attribute) and f.value.attr == "always":
                x, part = base(f.value.value)
                ent = (x, part, ".always", set().union(*[names_read(a) for a in n.args + [k.value for k in n.keywords]])
                       if n.args or n.keywords else set(), "args")
            elif c == "always_redraw" and n.args:
                p, q = getattr(n, "_parent", None), n
                while isinstance(p, ast.Attribute) or isinstance(p, ast.Call) and p.func is q:
                    q, p = p, getattr(p, "_parent", None)
                tgt = p.targets[0] if isinstance(p, ast.Assign) and len(p.targets) == 1 else None
                rd, how = callable_reads(n.args[0], fn, mm, chain)
                ent = (nm(tgt) if tgt is not None else None, False, "always_redraw", rd, how)
            elif c in ("f_always", "always") and isinstance(f, ast.Name) and n.args and isinstance(n.args[0], ast.Attribute):
                x, part = base(n.args[0].value)
                rd = set()
                for a in n.args[1:]:
                    rd |= callable_reads(a, fn, mm, chain)[0]
                ent = (x, part, c if c == "f_always" else "always()", rd, "args")
            if ent and ent[0]:
                follows.append({"name": ent[0], "part": ent[1], "spelling": ent[2], "reads": ent[3], "how": ent[4],
                                "fn": id(fn), "line": n.lineno, "file": os.path.relpath(mm.path, src)})

    def scoped(fn, name):
        return [f for f in follows if f["name"] == name and (name.startswith("self.") or f["fn"] == id(fn))]

    hold_cache = {}

    def holders(fn, name):
        """Names bound (in fn, or anywhere for self.*) to a group holding name, transitively; x itself excluded."""
        k = (id(fn), name)
        if k in hold_cache:
            return hold_cache[k]
        scope = [f for _, f in fns] if name.startswith("self.") else [fn]
        names, grew = {name}, True
        while grew:
            grew = False
            for sf in scope:
                for n in ast.walk(sf):
                    if isinstance(n, ast.Assign) and len(n.targets) == 1 and nm(n.targets[0]):
                        t, v = nm(n.targets[0]), n.value
                        if t in names:
                            continue
                        elts = v.args if isinstance(v, ast.Call) and callee(v) in ("VGroup", "Group", "VDict") else \
                            v.elts if isinstance(v, (ast.List, ast.Tuple)) else []
                        if any(base(a)[0] in names for a in elts if not isinstance(a, ast.Starred)):
                            names.add(t)
                            grew = True
                    if isinstance(n, ast.Call) and callee(n) in ("add", "add_to_back") and isinstance(n.func, ast.Attribute):
                        g = nm(n.func.value)
                        if g and g not in names and g != "self" and any(base(a)[0] in names for a in n.args):
                            names.add(g)
                            grew = True
        hold_cache[k] = names - {name}
        return hold_cache[k]

    def following(fn, operand, at):
        """[(follow, how)] for an operand: it follows ('direct'), or it holds a follower ('group')."""
        x, part = base(operand)
        if not x or part:
            return []
        later = lambda f: f["fn"] == id(fn) and f["line"] > at.lineno  # noqa: E731  attached after, in one function
        out = [(f, "direct") for f in scoped(fn, x) if not f["part"] and not later(f)]
        out += [(f, "group") for f in scoped(fn, x) if f["part"] and not later(f)]
        for f in follows:
            if f["name"] != x and (f["name"].startswith("self.") or f["fn"] == id(fn)) and not later(f) and \
                    x in holders(fn, f["name"]):
                out.append((f, "group"))
        return out

    def play_of(fn, n):
        for p in parents(n):
            if isinstance(p, ast.Call) and callee(p) == "play":
                return p
            if isinstance(p, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
                break
        p = getattr(n, "_parent", None)
        if isinstance(p, ast.Assign) and len(p.targets) == 1 and nm(p.targets[0]):
            v = nm(p.targets[0])
            for q in ast.walk(fn):
                if isinstance(q, ast.Call) and callee(q) == "play" and any(v in names_read(a) for a in q.args):
                    return q
        return None

    def animated_in(play, skip):
        """Names moved by the play's other animations: an animation's subject, a `.animate` root."""
        out = set()
        inner = {id(x) for x in ast.walk(skip)}
        for a in play.args:
            for x in ast.walk(a):
                if id(x) in inner or not isinstance(x, ast.Call):
                    continue
                c = callee(x)
                if c and c[:1].isupper() and (c in ns["ANIM"] or c not in ns["MOB"]) and c not in (
                        "AnimationGroup", "Succession", "LaggedStart") and x.args:
                    s = base(x.args[1] if c in ("PhaseFlow", "ApplyFunction", "ApplyPointwiseFunction",
                                                "ApplyMatrix", "ApplyComplexFunction") and len(x.args) > 1 else x.args[0])[0]
                    if s:
                        out.add(s)
                for y in ast.walk(x.func):
                    if isinstance(y, ast.Attribute) and y.attr == "animate":
                        s = base(y.value)[0]
                        if s:
                            out.add(s)
        return out

    for mm, fn in fns:
        for n in ast.walk(fn):
            if not isinstance(n, ast.Call):
                continue
            c, f = callee(n), n.func
            # ---------------------------------------------------------------- Job A simple forms
            if c in ("MoveToTarget", "Restore") and isinstance(f, ast.Name):
                row(c, mm, n)
            if c in ("generate_target", "save_state") and isinstance(f, ast.Attribute):
                row(c, mm, n)
            if c == "become" and isinstance(f, ast.Attribute):
                v = f.value
                while isinstance(v, (ast.Attribute, ast.Call)):
                    if isinstance(v, ast.Attribute) and v.attr == "animate":
                        row(".animate.become", mm, n)
                        break
                    v = v.func if isinstance(v, ast.Call) else v.value
            if c == "animate" and isinstance(f, ast.Attribute) and (n.keywords or n.args):
                for k in n.keywords:
                    row(".animate(...)", mm, n, arg=k.arg or "**", value=ast.unparse(k.value)[:120])
                for a in n.args:
                    row(".animate(...)", mm, n, arg="positional", value=ast.unparse(a)[:120])
            # ---------------------------------------------------------------- Transform family
            fam, author = fam_of(mm, n)
            if fam:
                cls = fam
                pos, dflt, _ = SIG[cls]
                got = {}
                starred = any(isinstance(a, ast.Starred) for a in n.args)
                for i, a in enumerate(n.args):
                    if isinstance(a, ast.Starred):
                        break
                    if author is None and i < len(pos):
                        got[pos[i]] = (a, "positional")
                for k in n.keywords:
                    if k.arg is None:
                        row("splat", mm, n, cls=author or cls, value=ast.unparse(k.value)[:120])
                    else:
                        got[k.arg] = (k.value, "keyword")
                row("call", mm, n, cls=cls, author=author, nargs=len(n.args), starred=starred)
                if author and len(n.args) > 2:
                    row("author positional", mm, n, cls=cls, author=author, nargs=len(n.args))
                for a in ARGS:
                    if a in got:
                        e, via = got[a]
                        d = is_default(a, e, cls)
                        row("arg", mm, n, cls=cls, author=author, arg=a, via=via, value=ast.unparse(e)[:160],
                            group=path_func_group(e) if a == "path_func" else None, default=d)
                if "target_mobject" in pos and author is None:
                    if "target_mobject" not in got and not starred:
                        row("target absent", mm, n, cls=cls)
                    elif "target_mobject" in got and isinstance(got["target_mobject"][0], ast.Constant) and \
                            got["target_mobject"][0].value is None:
                        row("target None", mm, n, cls=cls, via=got["target_mobject"][1])
                # ------------------------------------------------------------ B2: a morph whose operand follows
                ops = []
                if author is None and "target_mobject" in pos:
                    sa, ta = got.get("mobject"), got.get("target_mobject")
                    if sa:
                        ops.append(("source", sa[0]))
                    if ta:
                        ops.append(("target", ta[0]))
                elif cls == "MoveToTarget" and author is None and n.args:
                    ops.append(("source", n.args[0]))  # its target is source.target, a copy holding the same follows
                elif author is not None and len(n.args) >= 2:
                    ops += [("source", n.args[0]), ("target", n.args[1])]
                hits = []
                for role, e in ops:
                    for fo, how in following(fn, e, n):
                        hits.append((role, fo, how))
                if hits:
                    play = play_of(fn, n)
                    moved = animated_in(play, n) if play is not None else set()
                    src_name = base(ops[0][1])[0] if ops and ops[0][0] == "source" else None
                    why = set()
                    for role, fo, how in hits:
                        for r in fo["reads"]:
                            if r in moved:
                                why.add("animated in the play")
                            elif any(h in moved for h in holders(fn, r)):
                                why.add("a group holding it is animated in the play")
                            if scoped(fn, r):
                                why.add("it has a follow of its own")
                            if r == src_name and role == "target":
                                why.add("it is the morph's own source")
                    row("B2", mm, n, cls=author or cls, roles=sorted({h[0] for h in hits}),
                        spellings=sorted({h[1]["spelling"] for h in hits}), via=sorted({h[2] for h in hits}),
                        reads=sorted(set().union(*[h[1]["reads"] for h in hits]))[:12], play=play is not None,
                        moved=sorted(why), follow_at=[f'{h[1]["file"]}:{h[1]["line"]}' for h in hits][:4])
            # ---------------------------------------------------------------- B1: PhaseFlow on a follower
            if c == "PhaseFlow":
                mob = n.args[1] if len(n.args) > 1 else next((k.value for k in n.keywords if k.arg == "mobject"), None)
                if mob is not None:
                    hits = following(fn, mob, n)
                    if hits:
                        row("B1", mm, n, spellings=sorted({h[0]["spelling"] for h in hits}),
                            via=sorted({h[1] for h in hits}), follow_at=[f'{h[0]["file"]}:{h[0]["line"]}' for h in hits][:4])
                    else:
                        row("PhaseFlow", mm, n)
    for fo in follows:
        rows.append({"scene": key, "kind": "follow", "file": fo["file"], "line": fo["line"], "spelling": fo["spelling"]})
    return rows


# ---------------------------------------------------------------------------- populations (glyphs_all.py's code)
names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", open(os.path.join(REFROOT, "INDEX.md")).read(), re.M)))


def bname(b):
    return b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else None


entries, unparsed, nfiles = [], 0, 0
for v in names:
    sd = os.path.join(REFROOT, v, "source")
    if not os.path.isdir(sd):
        continue
    for dp, dns, fns_ in os.walk(sd, followlinks=True):
        dns.sort()
        if "media" in os.path.relpath(dp, sd).split(os.sep):
            continue
        for fn in sorted(fns_):
            if not fn.endswith(".py"):
                continue
            p = os.path.join(dp, fn)
            u = os.path.relpath(p, sd)
            try:
                text = open(p, errors="replace").read()
                tree = ast.parse(text)
            except Exception:  # noqa: BLE001
                unparsed += 1
                continue
            nfiles += 1
            cls = {n.name: n for n in ast.walk(tree) if isinstance(n, ast.ClassDef)}

            def chain(n, seen=()):
                out = [n]
                for b in n.bases:
                    bn = bname(b)
                    if bn in cls and bn not in seen and cls[bn] is not n:
                        out += chain(cls[bn], seen + (n.name,))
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
root_all = {"|".join(k): "|".join(find(k)) for k, _ in entries}

p1 = json.load(open(SCENES))["default"]
cp = json.load(open(COPIES))
root_p1 = {k: k for k in p1}
kept = {"|".join(x) for x in cp["kept"]}
for comp in cp["components"]:
    keys = ["|".join(x) for x in comp]
    rep = next((k for k in keys if k in kept), keys[0])
    for k in keys:
        root_p1[k] = rep

rows, failed = [], []
for key in sorted(set(root_all) | set(p1)):
    try:
        r = scan_scene(key)
    except RecursionError as e:
        failed.append((key, f"RecursionError: {str(e)[:80]}"))
        continue
    except Exception as e:  # noqa: BLE001
        failed.append((key, f"{type(e).__name__}: {str(e)[:120]}"))
        continue
    if r is None:
        failed.append((key, "source not parsed"))
        continue
    rows += r
with open(os.path.join(OUTDIR, "forms.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r, sort_keys=True) + "\n")
with open(os.path.join(OUTDIR, "forms_matches.jsonl"), "w") as f:  # the committed subset: every row but calls and follows
    for r in rows:
        if r["kind"] not in ("call", "follow", "PhaseFlow"):
            f.write(json.dumps(r, sort_keys=True) + "\n")


# ------------------------------------------------------------------------------------------------------ tables
def cnt(rs, pop):
    sc = {r["scene"] for r in rs}
    if pop == "all":
        sc &= set(root_all)
        return f"{len({root_all[s] for s in sc})} [{len(sc)}]"
    sc &= set(p1)
    return f"{len({root_p1[s] for s in sc})} [{len(sc)}]"


def both(rs):
    return f"{cnt(rs, 'all')} | {cnt(rs, 'p1')} | {len(rs)}"


def ex(rs, k=3):
    seen, out = set(), []
    for r in rs:
        if r["scene"] in seen:
            continue
        seen.add(r["scene"])
        v, _, s = r["scene"].split("|")
        out.append(f"{v}, {r['file']}, {s}, {r['line']}")
        if len(out) == k:
            break
    return "; ".join(out)


H = "| form | whole set: shape match, distinct [files] | P1 core: distinct [files] | sites (whole set) | examples (video, file, class, line) |"
S = "|---|---|---|---|---|"
by = C.defaultdict(list)
for r in rows:
    by[r["kind"]].append(r)
L = ["# AD15 public forms and V5's two shapes: a shape match", "",
     f"Whole owner set: {len(set(root_all.values()))} distinct scenes [{len(root_all)} entries], {nfiles} files parsed, "
     f"{unparsed} not. P1 core: {len(set(root_p1.values()))} distinct [{len(p1)} files]. Scenes the reader could not scan: "
     f"{len(failed)}" + (f" ({C.Counter(w.split(':')[0] for _, w in failed).most_common()})" if failed else "") +
     f". P1 core files outside the whole set's enumeration: {len(set(p1) - set(root_all))}.", "",
     "Counts are scenes that match (a distinct scene once, when any copy matches), files in brackets; `sites` counts "
     "call sites over the whole set's files (copies included).", "",
     "## Job A: forms", "", H, S]
for k in ("MoveToTarget", "Restore", "generate_target", "save_state", ".animate.become"):
    rs = [r for r in by[k]]
    L.append(f"| {k} | {both(rs)} | {ex(rs)} |")
an = by[".animate(...)"]
for a in sorted({r["arg"] for r in an}):
    rs = [r for r in an if r["arg"] == a]
    vals = C.Counter(r["value"] for r in rs if r["scene"] in root_all).most_common(6)
    L.append(f"| `.animate({a}=...)` (values: {', '.join(f'`{v}` {c}' for v, c in vals)}) | {both(rs)} | {ex(rs)} |")
L += ["", "### Transform-family calls, by class", "", H, S]
calls = by["call"]
for c in sorted({r["cls"] for r in calls}):
    rs = [r for r in calls if r["cls"] == c]
    au = sorted({r["author"] for r in rs if r["author"]})
    L.append(f"| {c}" + (f" (author subclasses: {', '.join(au)})" if au else "") + f" | {both(rs)} | {ex(rs, 2)} |")
MORPHS = ("Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform",
          "MoveToTarget", "FadeTransform", "FadeTransformPieces", "TransformMatchingTex", "TransformMatchingShapes")
L.append(f"| any Transform subclass (FadeIn, FadeOut, Indicate, Grow*, Rotate included) | {both(calls)} | |")
L.append(f"| a morph ({', '.join(MORPHS)}) | {both([r for r in calls if r['cls'] in MORPHS])} | |")
L += ["", "### Arguments on Transform-family calls", "",
      "`default` is against the class's effective default (its own signature, then Transform's, then Animation's; "
      "ReplacementTransform forces replace_mobject_with_target_in_scene=True); `?` is an expression whose value a "
      "static read cannot fix.", "", H, S]
args = by["arg"]
for a in ARGS:
    ra = [r for r in args if r["arg"] == a]
    for lab, sel in (("non-default", False), ("default", True), ("?", None)):
        for via in ("keyword", "positional"):
            rs = [r for r in ra if r["default"] is sel and r["via"] == via]
            if rs:
                L.append(f"| {a}, {lab}, by {via} | {both(rs)} | {ex(rs)} |")
L += ["", "### Values (sites over the whole set's files; non-default or undetermined only)", ""]
for a in ARGS:
    ra = [r for r in args if r["arg"] == a and r["default"] is not True and r["scene"] in root_all]
    if not ra:
        L.append(f"- {a}: none")
        continue
    vc = C.Counter(r["value"] for r in ra)
    L.append(f"- {a} ({len(ra)} sites, {len(vc)} values): " + ", ".join(f"`{v}` {c}" for v, c in vc.most_common(25)) +
             (" ..." if len(vc) > 25 else "") + "; by class: " +
             ", ".join(f"{r_} {c}" for r_, c in C.Counter(
                 r["cls"] + (f" ({r['author']})" if r["author"] else "") for r in ra).most_common()))
L += ["", "### path_func groups, with matched examples", ""]
pf = [r for r in args if r["arg"] == "path_func"]
for g, n_ in C.Counter(r["group"] for r in pf).most_common():
    rs = [r for r in pf if r["group"] == g]
    L.append(f"- `{g}` default={sorted({str(r['default']) for r in rs})}: {cnt(rs, 'all')} (P1 {cnt(rs, 'p1')}), "
             f"{n_} sites; e.g. " + "; ".join(f"{r['scene'].split('|')[0]}, {r['file']}, {r['scene'].split('|')[2]}, "
                                              f"{r['line']}: `{r['value'][:100]}`" for r in rs[:3]))
L += ["", "### target_mobject absent or None, and unread arguments", "", H, S]
for k in ("target absent", "target None", "splat", "author positional"):
    rs = by[k]
    L.append(f"| {k}" + (f" ({', '.join(f'{c} {n_}' for c, n_ in C.Counter(r['cls'] for r in rs).most_common())})"
                         if rs else "") + f" | {both(rs)} | {ex(rs)} |")
L += ["", "## Job B: V5's shapes", "", "Follow sites by spelling (every follow, matched or not):", "", H, S]
for sp in ("add_updater", ".always", "always_redraw", "f_always", "always()"):
    rs = [r for r in by["follow"] if r["spelling"] == sp]
    L.append(f"| {sp} | {both(rs)} | {ex(rs, 2)} |")
L += ["", H, S]
b1 = by["B1"]
L.append(f"| PhaseFlow, any | {both(by['PhaseFlow'] + b1)} | {ex(by['PhaseFlow'] + b1, 2)} |")
L.append(f"| B1 PhaseFlow on a follower or a group holding one | {both(b1)} | {ex(b1)} |")
for sp in ("add_updater", ".always", "always_redraw", "f_always", "always()"):
    for via in ("direct", "group"):
        rs = [r for r in b1 if sp in r["spellings"] and via in r["via"]]
        if rs:
            L.append(f"| B1, {sp}, {via} | {both(rs)} | {ex(rs)} |")
b2 = by["B2"]
b2p = [r for r in b2 if r["moved"]]
L.append(f"| B2 morph with a following operand | {both(b2)} | {ex(b2)} |")
for role in (["source"], ["target"], ["source", "target"]):
    rs = [r for r in b2 if r["roles"] == role]
    L.append(f"| B2, {' and '.join(role)} follows | {both(rs)} | {ex(rs)} |")
for sp in ("add_updater", ".always", "always_redraw", "f_always", "always()"):
    for via in ("direct", "group"):
        rs = [r for r in b2 if sp in r["spellings"] and via in r["via"]]
        if rs:
            L.append(f"| B2, {sp}, {via} | {both(rs)} | {ex(rs)} |")
L.append(f"| B2+ and a read moves during the play | {both(b2p)} | {ex(b2p)} |")
for w in ("animated in the play", "a group holding it is animated in the play", "it has a follow of its own",
          "it is the morph's own source"):
    rs = [r for r in b2p if w in r["moved"]]
    L.append(f"| B2+, {w} | {both(rs)} | {ex(rs)} |")
for sp in ("add_updater", ".always", "always_redraw", "f_always", "always()"):
    rs = [r for r in b2p if sp in r["spellings"]]
    if rs:
        L.append(f"| B2+, {sp} | {both(rs)} | {ex(rs)} |")
for role in (["source"], ["target"], ["source", "target"]):
    rs = [r for r in b2p if r["roles"] == role]
    L.append(f"| B2+, {' and '.join(role)} follows | {both(rs)} | {ex(rs)} |")
L += ["", "B2+ by morph class (sites): " + ", ".join(f"{c} {n_}" for c, n_ in C.Counter(r["cls"] for r in b2p).most_common())]
if failed:
    L += ["", "Not scanned: " + "; ".join(f"{k} ({w})" for k, w in failed[:20]) + (" ..." if len(failed) > 20 else "")]
open(os.path.join(OUTDIR, "forms.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
