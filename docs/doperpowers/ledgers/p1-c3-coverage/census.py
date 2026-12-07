#!/usr/bin/env python3
"""Count which names of the pinned Manim CE release real scenes use, into usage.json.

    C3_SOURCES=<dir of public clones> OWNER_ROOT=<the owner's reference set> \
        <venv with manim==0.20.1>/bin/python -I census.py

Two source sets, both read with `ast` and never run: the public corpus of S2's harvest
(the repositories and commits listed in public-repos.json, fetched by the caller), and
the owner's Manim CE videos, which are read where they lie. Only names that the pinned
release itself defines are written, and only as totals over a whole set, so nothing of
a script is written: no string, no identifier of its author's, no per-file record. A
name the release does not define is counted under "(other)" with no name, in every
field, and `check_names` refuses to write a file that holds any other key.

What is counted, per set (occurrences, and the number of files with at least one):
  names      a name of `from manim import *` read where the file does not rebind it
             (classes also when reached as an attribute, S2's rule, so its ranking
             and this one agree);
  methods    an attribute access whose name is a public method or property that some
             Mobject, Animation, Scene or camera class of the release defines, or one
             of the data attributes scenes read (`points`, `submobjects`, ...);
  animate    the method called on a `.animate` builder;
  kwargs     keyword arguments, per class constructed and per method called;
  bases      Manim classes that scene code subclasses, and which hooks it overrides;
  config     attributes of `config` and of a scene's `camera` that are read or set;
  imports    modules imported whose name begins with `manim`.
"""
from __future__ import annotations

import ast
import hashlib
import inspect
import json
import os
import re
import subprocess
import sys
import textwrap
import warnings
from collections import Counter, defaultdict
from pathlib import Path

warnings.simplefilter("ignore")
sys.dont_write_bytecode = True

import manim  # noqa: E402

assert manim.__version__ == "0.20.1", manim.__version__

HERE = Path(__file__).resolve().parent
INV = json.loads((HERE / "inventory.json").read_text())
SOURCES = Path(os.environ.get("C3_SOURCES", os.path.expanduser("~/.local/share/palladion-c3/sources")))
OWNER_ROOT = Path(os.environ.get("OWNER_ROOT", os.path.expanduser("~/.local/share/palladion-manim-ref")))
SKIP_DIRS = {".git", "node_modules", "site-packages", ".venv", "venv", "__pycache__", "media", "build", "dist"}

# ------------------------------------------------------------------ Manim's own names
TOP = {n: getattr(manim, n) for n in dir(manim) if not n.startswith("_")}


def kind_of(obj) -> str:
    if inspect.isclass(obj):
        return "class"
    if inspect.ismodule(obj):
        return "module"
    if callable(obj):
        return "function"
    return "constant"


TOP_KIND = {n: kind_of(o) for n, o in TOP.items()}
CLASS_CAT = {}
for c in INV["classes"]:
    CLASS_CAT.setdefault(c["name"], c["category"])
RATES = {r["name"] for r in INV["rate_functions"]}

# Public methods and properties of the on-screen class families, by name.
METHODS: dict[str, set[str]] = defaultdict(set)
import importlib  # noqa: E402

for c in INV["classes"]:
    cls = getattr(importlib.import_module(c["module"]), c["name"])
    for name, member in cls.__dict__.items():
        if name.startswith("_"):
            continue
        fn = member.__func__ if isinstance(member, (staticmethod, classmethod)) else member
        if isinstance(member, property) or inspect.isfunction(fn):
            METHODS[name].add(c["name"])
# Data attributes scenes read or write directly (instance state, not methods).
DATA_ATTRS = {"points", "submobjects", "updaters", "target", "saved_state", "tex_string", "tex_strings", "text",
              "original_text", "chars", "lines", "color", "stroke_color", "fill_color", "stroke_width", "fill_opacity",
              "stroke_opacity", "z_index", "animate", "camera", "renderer", "mobjects", "foreground_mobjects", "time",
              "frame", "frame_width", "frame_height", "frame_center", "background_color", "zoomed_camera",
              "zoomed_display", "x_axis", "y_axis", "z_axis", "axes", "coordinate_labels", "background_lines",
              "faded_lines", "x_range", "y_range", "z_range", "x_length", "y_length", "tip", "start", "end", "radius",
              "number", "value", "label", "brace", "vertices", "edges", "bars", "elements", "brackets", "rate_func",
              "run_time", "lag_ratio", "mobject", "starting_mobject", "underlying_function", "t_min", "t_max",
              "plane", "i_hat", "j_hat", "moving_vectors", "transformable_mobjects", "background_mobjects",
              "code", "line_numbers", "pixel_array", "phi", "theta", "focal_distance", "gamma",
              "zoom", "light_source", "frame_rate", "pixel_width", "pixel_height", "sections", "duration"}
_SOURCE = "\n".join(p.read_text(errors="replace") for p in sorted(Path(manim.__file__).parent.rglob("*.py")))
for a in sorted(DATA_ATTRS):
    # The list above is hand-written, so each name is checked against the release:
    # it must be assigned as an attribute or defined there, or the census stops.
    if not re.search(r"(\.%s\b[^=\n(]*=[^=]|^\s+%s\s*[:=]|def %s\()" % (a, a, a), _SOURCE, re.M):
        raise SystemExit(f"census: {a!r} is not an attribute the pinned release assigns or defines")
    METHODS.setdefault(a, set())
OTHER = "(other)"
CONFIG_KEYS = {k for k in dir(manim.config) if not k.startswith("_")}
RELEASE_MODULES = {m.name for m in __import__("pkgutil").walk_packages(manim.__path__, "manim.")} | {"manim"}


def _params(fn) -> set[str]:
    try:
        return {n for n, q in inspect.signature(fn).parameters.items()
                if q.kind not in (q.VAR_POSITIONAL, q.VAR_KEYWORD) and n not in ("self", "cls")}
    except (TypeError, ValueError):
        return set()


# Keyword names a constructor of the class accepts (its own and its bases'), and
# keyword names some method of that name accepts: the only keywords written by name.
CLASS_PARAMS: dict[str, set[str]] = defaultdict(set)
METHOD_PARAMS: dict[str, set[str]] = defaultdict(set)
for c in INV["classes"]:
    cls = getattr(importlib.import_module(c["module"]), c["name"])
    for k in cls.__mro__:
        init = k.__dict__.get("__init__")
        if init is not None:
            CLASS_PARAMS[c["name"]] |= _params(init)
    for name, member in cls.__dict__.items():
        fn = member.__func__ if isinstance(member, (staticmethod, classmethod)) else member
        if not name.startswith("_") and inspect.isfunction(fn):
            METHOD_PARAMS[name] |= _params(fn)

HOOKS = {"construct", "setup", "tear_down", "interpolate_mobject", "interpolate_submobject", "interpolate", "begin",
         "finish", "clean_up_from_scene", "generate_points", "init_points", "generate_target", "create_target",
         "create_starting_mobject", "update_mobjects", "get_all_mobjects", "get_sub_alpha", "update",
         "init_colors", "get_all_families_zipped", "set_points_by_ends", "add_tip", "get_piece_movement",
         "get_mobject_key", "get_mobject_parts"}


# ------------------------------------------------------------------ source units
def classify(src: str) -> str | None:
    """'ce', 'gl' or None (not a Manim file): S2's rule."""
    if re.search(r"^\s*(from\s+manimlib\b|import\s+manimlib\b|from\s+manim_imports_ext\b|"
                 r"import\s+manim_imports_ext\b|from\s+big_ol_pile_of_manim_imports\b|"
                 r"from\s+\S*big_ol_pile_of_manim_imports\b)", src, re.M):
        return "gl"
    if re.search(r"^\s*(from\s+manim(\.\w+)*\s+import\b|import\s+manim\b)", src, re.M):
        return "ce"
    return None


def doc_blocks(text: str):
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        m = re.match(r"^(\s*)\.\. (manim|code-block|code|testcode|sourcecode)::\s*(\S*)", lines[i])
        if not m or (m.group(2) != "manim" and m.group(3) not in ("python", "py", "")):
            i += 1
            continue
        ind = len(m.group(1))
        j = i + 1
        while j < len(lines) and (not lines[j].strip() or (len(lines[j]) - len(lines[j].lstrip()) > ind
                                                             and lines[j].lstrip().startswith(":"))):
            j += 1
        start = j
        while j < len(lines) and (not lines[j].strip() or len(lines[j]) - len(lines[j].lstrip()) > ind):
            j += 1
        code = textwrap.dedent("\n".join(lines[start:j]))
        if code.strip():
            yield code
        i = j


def md_blocks(text: str):
    for m in re.finditer(r"^```(?:python|py)\s*\n(.*?)^```", text, re.M | re.S):
        yield m.group(1)


def nb_code(raw: str) -> str:
    try:
        nb = json.loads(raw)
    except ValueError:
        return ""
    cells = nb.get("cells") or [c for ws in nb.get("worksheets", []) for c in ws.get("cells", [])]
    out = []
    for c in cells:
        if c.get("cell_type") == "code":
            src = c.get("source") or c.get("input") or ""
            src = "".join(src) if isinstance(src, list) else src
            out.append("\n".join("" if l.lstrip().startswith(("%", "!")) else l for l in src.splitlines()))
    return "\n\n".join(out)


def parse(code: str):
    try:
        return ast.parse(code)
    except (SyntaxError, ValueError):
        return None


def public_units(stats: Counter):
    """Manim CE units of the public corpus, each distinct content once (S2's rules)."""
    seen = set()
    repos = json.loads((HERE / "public-repos.json").read_text())["repos"]
    for r in repos:
        repo = r["repo"]
        root = SOURCES / repo.replace("/", "_")
        if not (root / ".done").exists():
            stats["missing_repo"] += 1
            continue
        core = repo == "ManimCommunity/manim"
        ls = subprocess.run(["git", "-C", str(root), "ls-files", "-z", "--", "*.py", "*.ipynb", "*.rst", "*.md"],
                            capture_output=True, text=True).stdout.split("\0")
        rels = sorted(x for x in ls if x and not (set(Path(x).parts[:-1]) & SKIP_DIRS))
        dirs = {str(Path(x).parent) for x in rels}
        libs = [Path(d) for d in dirs if f"{d}/mobject" in dirs and f"{d}/animation" in dirs]
        pending = []
        for rel in rels:
            pr = Path(rel)
            in_lib = any(l == pr.parent or l in pr.parents for l in libs)
            if in_lib and not core:
                continue
            f = root / rel
            try:
                if rel.endswith(".py"):
                    src = f.read_text(errors="replace")
                    if in_lib:
                        pending.extend((code, True) for code in doc_blocks(src))
                    else:
                        pending.append((src, False))
                elif rel.endswith(".ipynb"):
                    if f.stat().st_size < 20_000_000:
                        pending.append((nb_code(f.read_text(errors="replace")), False))
                elif core:
                    text = f.read_text(errors="replace")
                    pending.extend((code, True) for code in (doc_blocks(text) if rel.endswith(".rst") else md_blocks(text)))
            except OSError:
                stats["unreadable"] += 1
        flavoured = [(src, "ce" if doc else classify(src)) for src, doc in pending]
        flav = Counter(fl for _, fl in flavoured if fl)
        dominant = None
        if flav:
            fl, n = flav.most_common(1)[0]
            if n >= 0.9 * sum(flav.values()):
                dominant = fl
        for src, fl in flavoured:
            if fl is None:
                if dominant and re.search(r"\b(MathTex|Tex|TexText|TexMobject|TextMobject|OldTex)\s*\(", src):
                    fl = dominant
                else:
                    continue
            h = hashlib.sha1(src.encode()).hexdigest()
            if h in seen:
                continue
            seen.add(h)
            tree = parse(src)
            if tree is None:
                stats["syntax_error"] += 1
                continue
            stats["units_" + fl] += 1
            if fl == "ce":
                yield tree


def owner_units(stats: Counter):
    """The owner's scene scripts: every .py under <video>/source of the videos INDEX.md
    lists, except the copied assertion helper and render output; one unit per content."""
    names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (OWNER_ROOT / "INDEX.md").read_text(), re.M)))
    stats["videos"] = len(names)
    seen, seen_real = set(), set()
    for n in names:
        sd = OWNER_ROOT / n / "source"
        if not sd.is_dir():
            continue
        for dp, dns, fns in os.walk(sd, followlinks=True):
            dns.sort()
            if "media" in Path(dp).relative_to(sd).parts:
                continue
            for fn in sorted(fns):
                if not fn.endswith(".py") or fn == "scene_checks.py":
                    continue
                f = Path(dp) / fn
                real = os.path.realpath(f)
                if real in seen_real:
                    continue
                seen_real.add(real)
                src = f.read_text(errors="replace")
                h = hashlib.sha1(src.encode()).hexdigest()
                if h in seen:
                    continue
                seen.add(h)
                tree = parse(src)
                if tree is None:
                    stats["syntax_error"] += 1
                    continue
                stats["units"] += 1
                yield tree


# ------------------------------------------------------------------ counting
def bound_names(tree) -> set[str]:
    b = set()
    for n in ast.walk(tree):
        if isinstance(n, ast.Name) and isinstance(n.ctx, (ast.Store, ast.Del)):
            b.add(n.id)
        elif isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
            b.add(n.name)
        elif isinstance(n, ast.arg):
            b.add(n.arg)
    return b


class Tally:
    FIELDS = ("names", "methods", "animate", "bases", "hooks", "config", "camera", "imports")

    def __init__(self):
        self.units = 0
        self.count = {f: Counter() for f in self.FIELDS}
        self.files = {f: Counter() for f in self.FIELDS}
        self.kw_class: dict[str, Counter] = defaultdict(Counter)
        self.kw_method: dict[str, Counter] = defaultdict(Counter)

    def add(self, tree) -> None:
        self.units += 1
        shadow = bound_names(tree)
        local = {f: Counter() for f in self.FIELDS}
        for n in ast.walk(tree):
            if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Load):
                # A class or rate function counts under its bare name even where the
                # top-level namespace does not export it (imported from its module).
                if (n.id in TOP or n.id in CLASS_CAT or n.id in RATES) and n.id not in shadow:
                    local["names"][n.id] += 1
            elif isinstance(n, ast.Attribute):
                a = n.attr
                if a in CLASS_CAT or a in RATES:  # S2's rule for classes and rate functions
                    local["names"][a] += 1
                if a in METHODS:
                    local["methods"][a] += 1
                v = n.value
                if isinstance(v, ast.Attribute) and v.attr == "animate" or (
                        isinstance(v, ast.Call) and isinstance(v.func, ast.Attribute) and v.func.attr == "animate"):
                    local["animate"][a if a in METHODS else OTHER] += 1
                if isinstance(v, ast.Name) and v.id == "config" and "config" not in shadow:
                    local["config"][a if a in CONFIG_KEYS else OTHER] += 1
                if isinstance(v, ast.Attribute) and v.attr == "camera":
                    local["camera"][a if a in METHODS else OTHER] += 1
                # one more level: camera.frame.<x>
                if isinstance(v, ast.Attribute) and v.attr == "frame" and isinstance(v.value, ast.Attribute) \
                        and v.value.attr == "camera":
                    local["camera"]["frame." + a if a in METHODS else OTHER] += 1
            elif isinstance(n, ast.Subscript):
                if isinstance(n.value, ast.Name) and n.value.id == "config" and "config" not in shadow \
                        and isinstance(n.slice, ast.Constant) and isinstance(n.slice.value, str):
                    key = n.slice.value
                    local["config"][key if key in CONFIG_KEYS else OTHER] += 1
            elif isinstance(n, ast.ClassDef):
                for b in n.bases:
                    name = b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else None
                    if name in CLASS_CAT:
                        local["bases"][name] += 1
                        for item in n.body:
                            if isinstance(item, ast.FunctionDef) and item.name in HOOKS:
                                local["hooks"][f"{CLASS_CAT[name]}.{item.name}"] += 1
            elif isinstance(n, (ast.Import, ast.ImportFrom)):
                mods = [n.module] if isinstance(n, ast.ImportFrom) and n.module else [a.name for a in getattr(n, "names", [])] \
                    if isinstance(n, ast.Import) else []
                for m in mods:
                    if m.split(".")[0].startswith("manim"):
                        local["imports"][m if m in RELEASE_MODULES else OTHER] += 1
            if isinstance(n, ast.Call):
                f = n.func
                kws = [k.arg for k in n.keywords if k.arg]
                cname = f.id if isinstance(f, ast.Name) and f.id in CLASS_CAT and f.id not in shadow else \
                    f.attr if isinstance(f, ast.Attribute) and f.attr in CLASS_CAT else None
                if cname is not None:
                    self.kw_class[cname].update(k if k in CLASS_PARAMS[cname] else OTHER for k in kws)
                    self.kw_class[cname]["()"] += 1
                elif isinstance(f, ast.Attribute) and f.attr in METHOD_PARAMS:
                    # a method name Manim defines; the receiver may be anything, so only
                    # keywords some Manim method of this name accepts are written by name
                    self.kw_method[f.attr].update(k if k in METHOD_PARAMS[f.attr] else OTHER for k in kws)
                    self.kw_method[f.attr]["()"] += 1
        for f in self.FIELDS:
            self.count[f].update(local[f])
            self.files[f].update(local[f].keys())

    def dump(self) -> dict:
        out = {"units": self.units}
        for f in self.FIELDS:
            out[f] = {k: [v, self.files[f][k]] for k, v in sorted(self.count[f].items())}
        out["kwargs_class"] = {k: dict(sorted(v.items())) for k, v in sorted(self.kw_class.items())}
        out["kwargs_method"] = {k: dict(sorted(v.items())) for k, v in sorted(self.kw_method.items())}
        return out


def check_names(d: dict) -> None:
    """Refuses a set's record unless every key in it is a name the pinned release
    defines (or the unnamed "(other)" bucket), whatever the counting code did."""
    def bad(keys, allowed):
        return sorted(k for k in keys if k != OTHER and k not in allowed)
    frame = {"frame." + m for m in METHODS}
    hooks = {f"{c}.{h}" for c in ("mobject", "animation", "scene", "camera") for h in HOOKS}
    wrong = {
        "names": bad(d["names"], set(TOP) | set(CLASS_CAT) | RATES),
        "methods": bad(d["methods"], METHODS),
        "animate": bad(d["animate"], METHODS),
        "camera": bad(d["camera"], set(METHODS) | frame),
        "config": bad(d["config"], CONFIG_KEYS),
        "bases": bad(d["bases"], CLASS_CAT),
        "hooks": bad(d["hooks"], hooks),
        "imports": bad(d["imports"], RELEASE_MODULES),
        "kwargs_class": [f"{c}:{k}" for c, v in d["kwargs_class"].items()
                         for k in bad(v, CLASS_PARAMS[c] | {"()"})] + bad(d["kwargs_class"], CLASS_CAT),
        "kwargs_method": [f"{m}:{k}" for m, v in d["kwargs_method"].items()
                          for k in bad(v, METHOD_PARAMS[m] | {"()"})] + bad(d["kwargs_method"], METHOD_PARAMS),
    }
    n = {f: len(v) for f, v in wrong.items() if v}
    if n:  # counts only: the offending names are what must not be shown
        raise SystemExit(f"census: names the pinned release does not define would be written: {n}")


def main() -> None:
    which = sys.argv[1:] or ["public", "owner"]
    path = HERE / "usage.json"
    out = json.loads(path.read_text()) if path.exists() else {}
    out["manim_version"] = manim.__version__
    out["top_level_kinds"] = dict(sorted(TOP_KIND.items()))
    out["method_owners"] = {k: sorted(v)[:6] + (["..."] if len(v) > 6 else []) for k, v in sorted(METHODS.items())}
    for name, gen in (("public", public_units), ("owner", owner_units)):
        if name not in which:
            continue
        stats, t = Counter(), Tally()
        for tree in gen(stats):
            t.add(tree)
        out[name] = {"stats": dict(sorted(stats.items())), **t.dump()}
        check_names(out[name])
        print(name, dict(stats), "names", len(t.count["names"]), "methods", len(t.count["methods"]))
    path.write_text(json.dumps(out, indent=1, sort_keys=True) + "\n")


if __name__ == "__main__":
    main()
