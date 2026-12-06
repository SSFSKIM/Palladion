#!/usr/bin/env python3
"""Rank Manim CE 0.20.1 mobject / animation / rate-function usage across source sets.

Run with the venv that has manim==0.20.1 installed (names and default rate functions are
enumerated from the installed release; the sources themselves are only parsed with `ast`):
  ~/.local/share/palladion-spikes/s2/venv/bin/python -I rank_usage.py
Writes spikes/s2/corpus/usage-ranking.json (public CE + GL note), usage-ranking-owner.json
(owner + combined; counts only) and the same owner file under $S2/corpus/.
"""
import ast, inspect, json, sys, warnings
from collections import Counter, defaultdict
from pathlib import Path

warnings.simplefilter("ignore")
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import units

import manim
from manim import Animation, Mobject
from manim.mobject.opengl.opengl_mobject import OpenGLMobject
import manim.utils.rate_functions as rf

assert manim.__version__ == "0.20.1", manim.__version__
pub = [n for n in dir(manim) if not n.startswith("_")]
MOBS = sorted(n for n in pub if inspect.isclass(getattr(manim, n)) and issubclass(getattr(manim, n), (Mobject, OpenGLMobject)))
ANIMS = sorted(n for n in pub if inspect.isclass(getattr(manim, n)) and issubclass(getattr(manim, n), Animation))
RATES = sorted(n for n, f in inspect.getmembers(rf, inspect.isfunction)
               if f.__module__ == rf.__name__ and not n.startswith("_") and n not in ("unit_interval", "zero"))
# "Transform sites" = the Transform-named family (in CE FadeIn/Indicate/Grow* also subclass Transform)
TRANSFORMS = {n for n in ANIMS if "Transform" in n} | {"MoveToTarget"}
CATS = {"mobjects": set(MOBS), "animations": set(ANIMS), "rate_functions": set(RATES)}


def default_rate(cls):
    for k in cls.__mro__:
        if "__init__" in k.__dict__:
            try:
                p = inspect.signature(k.__init__).parameters.get("rate_func")
            except (TypeError, ValueError):
                continue
            if p is not None and p.default is not inspect.Parameter.empty:
                return getattr(p.default, "__name__", repr(p.default))
    return "smooth"


DEFAULT_RATE = {n: default_rate(getattr(manim, n)) for n in ANIMS}


def bound_names(tree):
    b = set()
    for n in ast.walk(tree):
        if isinstance(n, ast.Name) and isinstance(n.ctx, (ast.Store, ast.Del)):
            b.add(n.id)
        elif isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
            b.add(n.name)
        elif isinstance(n, ast.arg):
            b.add(n.arg)
    return b


def callee(c):
    return c.func.id if isinstance(c.func, ast.Name) else c.func.attr if isinstance(c.func, ast.Attribute) else None


class Tally:
    def __init__(self):
        self.count = {c: Counter() for c in CATS}
        self.files = {c: Counter() for c in CATS}
        self.units = 0
        self.d = Counter()                       # default-rate-function stats
        self.per_anim = defaultdict(Counter)

    def add(self, src):
        tree = ast.parse(src)
        self.units += 1
        shadow = bound_names(tree)
        local = {c: Counter() for c in CATS}
        parents = {}
        for p in ast.walk(tree):
            for ch in ast.iter_child_nodes(p):
                parents[ch] = p
        for n in ast.walk(tree):
            if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Load):
                ident = n.id
                if ident in shadow:
                    continue
            elif isinstance(n, ast.Attribute):
                ident = n.attr
            else:
                continue
            for c, names in CATS.items():
                if ident in names:
                    local[c][ident] += 1
        for c in CATS:
            self.count[c].update(local[c])
            self.files[c].update(local[c].keys())

        def rate_state(call):
            """'explicit' if this call or an enclosing call passes rate_func, 'unknown' if a
            **kwargs splat could, else 'default'."""
            node, splat = call, False
            while node is not None:
                if isinstance(node, ast.Call):
                    for k in node.keywords:
                        if k.arg == "rate_func":
                            return "explicit"
                        if k.arg is None:
                            splat = True
                if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
                    break
                node = parents.get(node)
            return "unknown" if splat else "default"

        for n in ast.walk(tree):
            if not isinstance(n, ast.Call):
                continue
            name = callee(n)
            if name == "play" and isinstance(n.func, ast.Attribute):
                self.d["play:" + rate_state(n)] += 1
                for a in n.args:  # .animate builders passed straight to play
                    t = a
                    while isinstance(t, ast.Call) and isinstance(t.func, ast.Attribute):
                        t = t.func.value
                        if isinstance(t, ast.Attribute) and t.attr == "animate":
                            self.d["animate_in_play:" + rate_state(n)] += 1
                            break
            elif name in CATS["animations"] and not (isinstance(n.func, ast.Name) and name in shadow):
                st = rate_state(n)
                self.per_anim[name][st] += 1
                if name in TRANSFORMS:
                    self.d["transform_family:" + st] += 1
                self.d["animation_ctor:" + st] += 1

    def ranking(self):
        return {c: [{"name": k, "count": v, "files": self.files[c][k]}
                    for k, v in sorted(self.count[c].items(), key=lambda kv: (-kv[1], kv[0]))]
                for c in CATS}

    def defaults(self):
        g = lambda p: {s: self.d[f"{p}:{s}"] for s in ("default", "explicit", "unknown")}
        return {"play_sites": g("play"), "animate_builder_in_play": g("animate_in_play"),
                "transform_family_ctor_sites": g("transform_family"), "all_animation_ctor_sites": g("animation_ctor"),
                "per_animation": [{"name": k, "default_rate_func": DEFAULT_RATE[k], **{s: v[s] for s in ("default", "explicit", "unknown")}}
                                  for k, v in sorted(self.per_anim.items(), key=lambda kv: -sum(kv[1].values()))]}

    def merge(self, o):
        t = Tally()
        for x in (self, o):
            for c in CATS:
                t.count[c].update(x.count[c]); t.files[c].update(x.files[c])
            t.units += x.units; t.d.update(x.d)
            for k, v in x.per_anim.items():
                t.per_anim[k].update(v)
        return t


ce, gl, own, ce_h = Tally(), Tally(), Tally(), Tally()
pst, ost = Counter(), Counter()
AI = {r for r, tags in units.read_repos(with_tags=True) if "ai" in tags}
for u in units.public_units(stats=pst):
    (ce if u["flavor"] == "ce" else gl).add(u["src"])
    if u["flavor"] == "ce" and u["repo"] not in AI:
        ce_h.add(u["src"])
for u in units.owner_units(ost):
    own.add(u["src"])
both = ce.merge(own)

method = {
    "names": f"enumerated from installed manim {manim.__version__}: public names in `manim` that subclass "
             "Mobject/OpenGLMobject (mobjects) or Animation (animations); functions defined in "
             "manim.utils.rate_functions except the unit_interval/zero decorators",
    "counting": "per source unit, AST Name(Load) or Attribute nodes whose identifier is the name (calls, "
                "references, base classes, rate_func=<name>, rate_functions.<name>); Name hits are dropped "
                "in a unit that binds that identifier itself (assignment/def/class/arg). Identical-content "
                "files counted once. `files` = units with >=1 hit.",
    "default_rate_func": "per call site: 'explicit' if the call or any enclosing call (play, AnimationGroup, ...) "
                         "passes rate_func=; 'unknown' if a **kwargs splat could; else 'default'. "
                         "default_rate_func per class is read from the 0.20.1 __init__ signatures (MRO).",
    "public_units": dict(pst), "owner_units": dict(ost),
    "name_counts": {c: len(v) for c, v in CATS.items()},
}
corpus = Path(__file__).resolve().parents[1] / "corpus"
public = {"method": method, "manim_version": manim.__version__,
          "public_ce": {"units": ce.units, **ce.ranking(), "default_rate_func": ce.defaults()},
          "public_ce_human_repos": {"note": "public CE minus repos tagged `ai` in repos.txt",
                                    "units": ce_h.units, **ce_h.ranking(), "default_rate_func": ce_h.defaults()},
          "gl_only_note": {"note": "ManimGL sources counted with the same CE names; unranked context, "
                                   "not the parity reference (GL APIs differ, e.g. ShowCreation, TexText).",
                           "units": gl.units, "counts": {c: dict(gl.count[c]) for c in CATS}}}
owner = {"method": method, "manim_version": manim.__version__,
         "owner": {"units": own.units, **own.ranking(), "default_rate_func": own.defaults()},
         "combined_ce": {"units": both.units, **both.ranking(), "default_rate_func": both.defaults()}}
(corpus / "usage-ranking.json").write_text(json.dumps(public, indent=1))
(corpus / "usage-ranking-owner.json").write_text(json.dumps(owner, indent=1))
(units.S2 / "corpus").mkdir(parents=True, exist_ok=True)
(units.S2 / "corpus" / "usage-ranking-owner.json").write_text(json.dumps(owner, indent=1))
for label, t in (("public CE", ce), ("public CE human", ce_h), ("owner", own), ("combined CE", both)):
    r = t.ranking()
    print(f"== {label}: {t.units} units")
    for c in CATS:
        print(f"  {c}: " + ", ".join(f'{x["name"]} {x["count"]}' for x in r[c][:30]))
    print("  defaults:", json.dumps({k: v for k, v in t.defaults().items() if k != "per_animation"}))
