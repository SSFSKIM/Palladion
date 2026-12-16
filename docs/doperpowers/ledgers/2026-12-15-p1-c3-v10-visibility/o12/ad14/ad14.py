"""AD14's shape in the owner's scenes (V10 for V12 and C3, 2026-12-16): a conservative static shape match, not a
proved release list write or a scene run.

Inside one function a scene class reaches (its methods and the author helpers they call), a name g is bound to a
group, Group/VGroup(p, ...) or one that later receives g.add(p), or to a node-owning object (Text, MathTex, Tex,
Axes, a layout class, ...). g is on screen: self.add(g), a play naming g, or a holder h (bound to a group holding g)
on screen. A played ReplacementTransform then replaces a member of g: a name in g's members, g[i], or a name bound
to g[i]. After that play, in source order:
  later-play   a play names g or a holder of g (g.animate, FadeOut(g), Indicate(g), x.animate.next_to(g), ...);
  live-reader  a live reader of g exists in the function: an add_updater/always_redraw/f_always callable naming g
               (C3's live-dot case: the follower keeps reading the replaced member's box).
Buckets by g's kind: `plain group` (Group/VGroup) and `node-owning, indexed` (g[i] or a name bound to g[i] is the
replaced source). Counts are distinct scenes (P1's copies.json `kept`) first, then files in brackets.

    <pinned venv>/bin/python -I ad14.py REFROOT scenes.json copies.json redraw.py OUTDIR
"""
import ast
import collections as C
import json
import os
import sys

REFROOT, SCENES, COPIES, REDRAW, OUTDIR = sys.argv[1:6]
os.makedirs(OUTDIR, exist_ok=True)
_src = ast.parse(open(REDRAW).read())
ns = {"ast": ast, "os": os, "C": C}
exec("import manim\nMOB = {n for n, o in vars(manim).items() if isinstance(o, type) and issubclass(o, manim.Mobject)}",
     ns)
for n in _src.body:  # redraw.py's module walk, taken verbatim
    if isinstance(n, (ast.FunctionDef, ast.ClassDef)) and n.name in (
            "parse", "Mod", "mod_for", "sibling", "resolve_name", "class_chain", "method", "enclosing_fns",
            "root_name") or isinstance(n, ast.Assign) and any(getattr(t, "id", "") == "_mods" for t in n.targets):
        exec(compile(ast.Module([n], []), "redraw.py", "exec"), ns)
mod_for, resolve_name, class_chain, root_name = ns["mod_for"], ns["resolve_name"], ns["class_chain"], ns["root_name"]
MOB = ns["MOB"]
GROUPS = {"VGroup", "Group", "VDict"}
NODE_OWNERS = {"Text", "MathTex", "Tex", "MarkupText", "Paragraph", "BulletedList", "Title", "Axes", "NumberPlane",
               "NumberLine", "ThreeDAxes", "ComplexPlane", "PolarPlane", "BarChart", "Table", "MathTable",
               "MobjectTable", "IntegerTable", "DecimalTable", "Matrix", "IntegerMatrix", "DecimalMatrix",
               "MobjectMatrix", "Code", "DecimalNumber", "Integer", "Variable", "Brace", "BraceLabel", "SingleStringMathTex"}
LIVE = {"add_updater", "always_redraw", "f_always", "always"}


def name_of(e):
    if isinstance(e, ast.Name):
        return e.id
    if isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self":
        return "self." + e.attr
    return None


def ctor(v):
    if isinstance(v, ast.Call):
        f = v.func
        nm = f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None
        if nm in GROUPS:
            return "group", nm
        if nm in NODE_OWNERS:
            return "node", nm
        if isinstance(f, ast.Attribute) and nm in ("copy", "set_color", "scale", "move_to", "next_to", "shift",
                                                     "arrange", "to_edge", "set_z_index"):
            return ctor(f.value)
    return None


def names_in(e):
    out = set()
    for n in ast.walk(e):
        x = name_of(n)
        if x:
            out.add(x)
    return out


ANIM_NAMES = None


def rt_of(call):
    for k in call.keywords:
        if k.arg == "run_time" and isinstance(k.value, ast.Constant) and isinstance(k.value.value, (int, float)):
            return float(k.value.value)
    return 1.0


def anims_in(play):
    """(animation call, its subject name, run_time, inside a Succession) for each animation call in a play."""
    out = []

    def walk(n, in_seq):
        if isinstance(n, ast.Call):
            f = n.func
            nm = f.id if isinstance(f, ast.Name) else None
            seq = in_seq or nm in ("Succession", "LaggedStart", "LaggedStartMap")
            if nm and nm[:1].isupper() and nm not in GROUPS and nm not in ("Succession", "AnimationGroup", "LaggedStart",
                                                                           "Wait") and n.args:
                subj = n.args[0]
                sn = name_of(subj.value) + "[]" if isinstance(subj, ast.Subscript) and name_of(subj.value) else name_of(subj)
                if sn:
                    out.append((n, sn, rt_of(n), in_seq))
            for a in list(n.args) + [k.value for k in n.keywords]:
                walk(a, seq)
    for a in play.args:
        walk(a, False)
    return out


def nest_scan(fn, members, alias):
    """C3's suspension miss: in one play, an animation of a parent g runs longer than an animation of its child p
    (a member, g[i] or a name bound to g[i]), or the child's sits in a Succession/LaggedStart. Returns
    [(g, p, play line, the child has a live updater)]."""
    upd = set()
    for n in ast.walk(fn):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr in ("add_updater", "always"):
            x = name_of(n.func.value)
            if x:
                upd.add(x)
        if isinstance(n, ast.Assign) and isinstance(n.value, ast.Call) and isinstance(n.value.func, ast.Name) and \
                n.value.func.id == "always_redraw":
            x = name_of(n.targets[0])
            if x:
                upd.add(x)
    out = []
    for p in (n for n in ast.walk(fn) if is_play(n)):
        an = anims_in(p)
        for ca, g, rg, _ in an:
            if g.endswith("[]"):
                continue
            for cb, c, rc, seq in an:
                if cb is ca:
                    continue
                child = (c.endswith("[]") and c[:-2] == g) or c in members.get(g, ()) or alias.get(c) == g
                if child and (rc < rg or seq):
                    out.append({"g": g, "child": c, "line": p.lineno, "child_updater": c in upd or c[:-2] in upd})
    return out


def is_play(n):
    return isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr in ("play",) and \
        isinstance(n.func.value, ast.Name) and n.func.value.id == "self"


def scan(fn):
    """Matches in one function: [(g, bucket, rt_line, kinds, holder)]."""
    calls = sorted((n for n in ast.walk(fn) if isinstance(n, (ast.Call, ast.Assign))),
                   key=lambda n: (n.lineno, n.col_offset))
    kind, members, alias = {}, C.defaultdict(set), {}  # g -> (group|node, ctor); g -> member names; p -> (g, idx)
    holders = C.defaultdict(set)  # g -> names of groups holding it
    for n in calls:
        if isinstance(n, ast.Assign) and len(n.targets) == 1:
            t = name_of(n.targets[0])
            if not t:
                continue
            k = ctor(n.value)
            if k:
                kind[t] = k
                if k[0] == "group":
                    args = n.value.args if isinstance(n.value, ast.Call) else []
                    for a in args:
                        a = a.value if isinstance(a, ast.Starred) else a
                        x = name_of(a)
                        if x:
                            members[t].add(x)
                            holders[x].add(t)
            if isinstance(n.value, ast.Subscript):
                g = name_of(n.value.value)
                if g:
                    alias[t] = g
        elif isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "add":
            g = name_of(n.func.value)
            if g and g != "self":
                for a in n.args:
                    x = name_of(a)
                    if x:
                        members[g].add(x)
                        holders[x].add(g)
                kind.setdefault(g, ("group", "add"))

    def all_holders(g, seen=None):
        seen = seen or set()
        for h in holders.get(g, ()):
            if h not in seen:
                seen.add(h)
                all_holders(h, seen)
        return seen

    on_screen = {}  # g -> first line on screen
    plays = []
    for n in calls:
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr in ("add", "add_foreground_mobjects") \
                and isinstance(n.func.value, ast.Name) and n.func.value.id == "self":
            for x in names_in(ast.Tuple(elts=n.args, ctx=ast.Load())):
                on_screen.setdefault(x, n.lineno)
        if is_play(n):
            plays.append(n)
            for x in names_in(ast.Tuple(elts=n.args, ctx=ast.Load())):
                on_screen.setdefault(x, n.lineno)
    live = set()
    for n in ast.walk(fn):
        if isinstance(n, ast.Call):
            f = n.func
            nm = f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None
            if nm in LIVE:
                for a in n.args:
                    live |= names_in(a)
    NEST.extend(nest_scan(fn, members, alias))
    out = []
    for p in plays:
        for a in ast.walk(p):
            if not (isinstance(a, ast.Call) and isinstance(a.func, ast.Name) and a.func.id == "ReplacementTransform"
                    and a.args):
                continue
            src = a.args[0]
            cands = []
            if isinstance(src, ast.Subscript) and name_of(src.value):
                cands.append((name_of(src.value), "indexed"))
            s = name_of(src)
            if s:
                if s in alias:
                    cands.append((alias[s], "indexed"))
                for g, ms in members.items():
                    if s in ms:
                        cands.append((g, "member"))
            if cands:
                FUNNEL["RT of a member or g[i]"].add(KEY[0])
            for g, how in cands:
                if g not in kind:
                    FUNNEL["g's kind unknown (bound by a helper or a parameter)"].add(KEY[0])
                    continue
                FUNNEL["g bound in the function"].add(KEY[0])
                hs = all_holders(g)
                shown = min([on_screen[x] for x in {g} | hs if x in on_screen] or [10 ** 9])
                if shown >= p.lineno:
                    continue
                FUNNEL["g on screen before the play"].add(KEY[0])
                later = [q for q in plays if q.lineno > p.lineno and names_in(ast.Tuple(elts=q.args, ctx=ast.Load()))
                         & ({g} | hs)]
                kinds = []
                if later:
                    kinds.append("later-play")
                if ({g} | hs) & live:
                    kinds.append("live-reader")
                if not kinds:
                    continue
                gk = kind[g][0]
                if gk == "node" and how == "indexed":
                    bucket = "node-owning, indexed"
                elif gk == "group":
                    bucket = "plain group"
                else:
                    continue
                out.append({"g": g, "ctor": kind[g][1], "bucket": bucket, "rt_line": p.lineno, "kinds": kinds,
                            "holders": sorted(hs), "later_lines": [q.lineno for q in later][:5]})
    return out


scenes = json.load(open(SCENES))["default"]
kept = {tuple(x) for x in json.load(open(COPIES))["kept"]}
rows, NEST, nest_rows = [], [], []
FUNNEL, KEY = C.defaultdict(set), [None]
for key in sorted(scenes):
    KEY[0] = key
    video, unit, scene = key.split("|")
    src = os.path.join(REFROOT, video, "source")
    m = mod_for(os.path.join(src, unit), src)
    if m.tree is None:
        continue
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
    for mm, fn in fns:
        NEST.clear()
        hits = scan(fn)
        for h in NEST:
            nest_rows.append({"scene": key, "file": os.path.relpath(mm.path, src), "function": fn.name, **h})
        for hit in hits:
            rows.append({"scene": key, "distinct": (video, unit, scene) in kept, "file": os.path.relpath(mm.path, src),
                         "function": fn.name, **hit})

with open(os.path.join(OUTDIR, "ad14_matches.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")


def fmt(keys):
    keys = set(keys)
    return f"{len({k for k in keys if tuple(k.split('|')) in kept})} [{len(keys)}]"


L = ["# AD14's shape in the owner's scenes: a conservative static shape match, not a proved release list write or a "
     "scene run", "", f"Population: P1's core scenes, {fmt(scenes)} (distinct [files]).", "",
     "| bucket | later play uses g | live reader of g | either |", "|---|---|---|---|"]
for b in ("plain group", "node-owning, indexed"):
    rb = [r for r in rows if r["bucket"] == b]
    L.append(f"| {b} | {fmt(r['scene'] for r in rb if 'later-play' in r['kinds'])} | "
             f"{fmt(r['scene'] for r in rb if 'live-reader' in r['kinds'])} | {fmt(r['scene'] for r in rb)} |")
L += ["", "Funnel (scenes reaching each step): " + "; ".join(f"{k} {fmt(v)}" for k, v in FUNNEL.items())]
L += ["", f"Any bucket: {fmt(r['scene'] for r in rows)}; with a live reader: "
      f"{fmt(r['scene'] for r in rows if 'live-reader' in r['kinds'])}.", "", "## Matches (distinct scenes)", "",
      "| scene | file | function | g (ctor) | bucket | replaced at | later plays | live |", "|---|---|---|---|---|---|---|---|"]
for r in rows:
    if r["distinct"]:
        L.append(f"| {r['scene'].split('|')[0]} {r['scene'].split('|')[2]} | {r['file']} | {r['function']} | "
                 f"{r['g']} ({r['ctor']}) | {r['bucket']} | {r['rt_line']} | {r['later_lines']} | "
                 f"{'yes' if 'live-reader' in r['kinds'] else ''} |")
L += ["", "## C3's suspension miss: a child's animation ending inside its parent's longer one, in one play", "",
      f"Scenes: {fmt(r['scene'] for r in nest_rows)}; with a live updater on the child: "
      f"{fmt(r['scene'] for r in nest_rows if r['child_updater'])}. Refused today for other reasons: see P1's "
      "scenes.json (the census verdict per scene).", ""]
st = json.load(open(SCENES))["default"]
L.append("Of those, P1's census verdict: " + ", ".join(f"{v} {fmt(k for k in {r['scene'] for r in nest_rows} if st[k]['verdict'] == v)}"
                                                     for v in ("builds", "refused", "release-error")))
L += ["", "| scene | file | function | parent | child | play line | child updater |", "|---|---|---|---|---|---|---|"]
for r in nest_rows:
    if tuple(r["scene"].split("|")) in kept:
        L.append(f"| {r['scene'].split('|')[0]} {r['scene'].split('|')[2]} | {r['file']} | {r['function']} | {r['g']} | "
                 f"{r['child']} | {r['line']} | {'yes' if r['child_updater'] else ''} |")
json.dump({"funnel": {k: sorted(v) for k, v in FUNNEL.items()}, "nest": nest_rows},
          open(os.path.join(OUTDIR, "ad14_extra.json"), "w"), indent=0)
open(os.path.join(OUTDIR, "ad14.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L[:12]))
