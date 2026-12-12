"""Static count (C3's ask, 2026-12-12): updaters in the owner's set whose body reads opacity (get_fill_opacity,
get_stroke_opacity, get_opacity, the fill_opacity and stroke_opacity attributes), by scenes, files and videos.
python3 -I opacity_scan.py REFROOT LISTS.jsonl
An updater is the callable given to add_updater or always_redraw: a lambda, a def found by name in an enclosing scope
or the module, or self.<method> of the enclosing class; its body is read with one level into same-file functions it
calls by name. A scene counts when its class lexically holds such a site, or names a function or class (of any file
of its video) that holds one: an upper bound for the second kind (naming is not calling)."""
import ast, collections as C, hashlib, json, os, re, sys
from pathlib import Path
ROOT = Path(sys.argv[1]).expanduser()
READS = {"get_fill_opacity", "get_stroke_opacity", "get_opacity", "fill_opacity", "stroke_opacity"}
names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (ROOT / "INDEX.md").read_text(), re.M)))


def reads_in(node):
    return sorted({n.attr for n in ast.walk(node) if isinstance(n, ast.Attribute) and n.attr in READS})


class Scan(ast.NodeVisitor):
    def __init__(self, tree):
        self.tree, self.stack, self.sites = tree, [], []
        self.funcs = {n.name: n for n in ast.walk(tree) if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))}

    def generic_visit(self, node):
        push = isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef))
        if push:
            self.stack.append(node)
        if isinstance(node, ast.Call):
            self.call(node)
        super().generic_visit(node)
        if push:
            self.stack.pop()

    def resolve(self, arg):
        if isinstance(arg, ast.Lambda):
            return arg
        if isinstance(arg, ast.Name):
            for scope in reversed(self.stack):
                for n in ast.walk(scope):
                    if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)) and n.name == arg.id and n is not scope:
                        return n
            return self.funcs.get(arg.id)
        if isinstance(arg, ast.Attribute) and isinstance(arg.value, ast.Name) and arg.value.id == "self":
            cls = next((s for s in reversed(self.stack) if isinstance(s, ast.ClassDef)), None)
            if cls is not None:
                for n in cls.body:
                    if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)) and n.name == arg.attr:
                        return n
        return None

    def call(self, node):
        f = node.func
        name = f.attr if isinstance(f, ast.Attribute) else f.id if isinstance(f, ast.Name) else None
        if name not in ("add_updater", "always_redraw") or not node.args:
            return
        body = self.resolve(node.args[0])
        r = set(reads_in(body)) if body is not None else set()
        if body is not None:  # one level into same-file functions called by name
            for c in ast.walk(body):
                if isinstance(c, ast.Call) and isinstance(c.func, ast.Name) and c.func.id in self.funcs:
                    r |= set(reads_in(self.funcs[c.func.id]))
        self.sites.append({"line": node.lineno, "kind": name, "resolved": body is not None, "reads": sorted(r),
                           "owners": [s.name for s in self.stack]})


# the scenes: as the list pass names them (video, unit, scene)
scenes = C.defaultdict(list)
for l in open(sys.argv[2]):
    d = json.loads(l)
    if d["t"] == "scene":
        scenes[(d["video"], d["unit"])].append(d["scene"])
sites, holders = [], C.defaultdict(set)  # holders[video] = names of top-level defs/classes holding an opacity-reading site
trees = {}
for v in names:
    sd = ROOT / v / "source"
    if not sd.is_dir():
        continue
    for dp, dns, fns in os.walk(sd, followlinks=True):
        dns.sort()
        if "media" in Path(dp).relative_to(sd).parts:
            continue
        for fn in sorted(fns):
            if not fn.endswith(".py") or fn == "scene_checks.py":
                continue
            p = Path(dp) / fn
            rel = str(p.relative_to(sd))
            try:
                tree = ast.parse(p.read_text(errors="replace"))
            except SyntaxError:
                continue
            trees[(v, rel)] = tree
            s = Scan(tree)
            s.visit(tree)
            for x in s.sites:
                x.update(video=v, unit=rel)
                sites.append(x)
                if x["reads"] and x["owners"]:
                    holders[v].add(x["owners"][0])
opac = [x for x in sites if x["reads"]]
P = print
P(f"updater sites (add_updater, always_redraw) in the owner's sources: {len(sites)}, resolved {sum(x['resolved'] for x in sites)}; "
  f"reading opacity: {len(opac)} in {len({(x['video'], x['unit']) for x in opac})} files, {len({x['video'] for x in opac})} videos")
P("  reads:", dict(C.Counter(r for x in opac for r in x["reads"])), "kinds:", dict(C.Counter(x["kind"] for x in opac)))
lex, named = set(), set()
for (v, u), ss in scenes.items():
    tree = trees.get((v, u))
    if tree is None:
        continue
    for cls in [n for n in tree.body if isinstance(n, ast.ClassDef) and n.name in ss]:
        mine = [x for x in opac if x["video"] == v and x["unit"] == u and x["owners"][:1] == [cls.name]]
        if mine:
            lex.add((v, u, cls.name))
            continue
        refs = {n.id for n in ast.walk(cls) if isinstance(n, ast.Name)} | {n.attr for n in ast.walk(cls) if isinstance(n, ast.Attribute)}
        if refs & holders[v]:
            named.add((v, u, cls.name))
fv = lambda ks: f"{len(ks)} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
allsc = {(v, u, s) for (v, u), ss in scenes.items() for s in ss}
P(f"population: the list pass's {fv(allsc)} (all scenes; a static count has no play-count concern)")
P(f"scenes holding an opacity-reading updater in their own class: {fv(lex)}")
P(f"scenes naming a helper (any file of the video) that holds one: {fv(named)}")
P(f"either: {fv(lex | named)}")
