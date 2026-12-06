"""Static extraction of LaTeX strings from Manim scripts and Manim Tex-cache files.

Never imports or executes the code it reads: scripts are parsed with `ast` only.
"""
from __future__ import annotations

import ast
import hashlib
import re
from collections import Counter

# ---------------------------------------------------------------- normalisation

_WS = re.compile(r"\s+")


def norm_key(s: str) -> str:
    return _WS.sub(" ", s.strip())


# ---------------------------------------------------------------- classification

def classify(src: str) -> str | None:
    """'ce', 'gl' or None (not a Manim file)."""
    if re.search(r"^\s*(from\s+manimlib\b|import\s+manimlib\b|from\s+manim_imports_ext\b|"
                 r"import\s+manim_imports_ext\b|from\s+big_ol_pile_of_manim_imports\b|"
                 r"from\s+\S*big_ol_pile_of_manim_imports\b)", src, re.M):
        return "gl"
    if re.search(r"^\s*(from\s+manim(\.\w+)*\s+import\b|import\s+manim\b)", src, re.M):
        return "ce"
    return None


# ---------------------------------------------------------------- constructor tables
# value: (mode, default separator). mode 'math' = whole joined string is math;
# 'text' = text-mode LaTeX, only its math segments are extracted.
CE_CTORS = {
    "MathTex": ("math", " "),
    "SingleStringMathTex": ("math", " "),
    "TexMobject": ("math", " "),        # legacy CE (<=0.1)
    "Tex": ("text", ""),               # CE Tex: arg_separator=""
    "TextMobject": ("text", ""),       # legacy CE
    "Title": ("text", ""),
    "BulletedList": ("items", ""),     # each item a separate text line
}
GL_CTORS = {
    # current manimlib: Tex/TexText join with " " (tex_mobject.py); OldTex* with "".
    "Tex": ("math", " "),
    "MTex": ("math", " "),
    "SingleStringTex": ("math", ""),
    "OldTex": ("math", ""),
    "TexMobject": ("math", " "),       # pre-2021 manimlib CONFIG arg_separator " "
    "TexText": ("text", " "),
    "MTexText": ("text", " "),
    "OldTexText": ("text", ""),
    "TextMobject": ("text", ""),
    "Title": ("text", ""),
    "BulletedList": ("items", ""),
}
# helper methods/classes whose string args are typeset as math:
#   name -> (positional indices, keyword names)
MATH_HELPERS = {
    "get_axis_labels": ((0, 1), ("x_label", "y_label")),
    "get_x_axis_label": ((0,), ("label", "label_tex")),
    "get_y_axis_label": ((0,), ("label", "label_tex")),
    "get_graph_label": ((1,), ("label",)),
    "get_tex": ("*", ()),              # Brace.get_tex(*tex)
    "BraceLabel": ((1,), ("text",)),   # label_constructor defaults to MathTex
    "Variable": ((1,), ("label",)),    # CE Variable label -> MathTex
}
TEXT_HELPERS = {
    "BraceText": ((1,), ("text",)),
    "get_text": ("*", ()),             # Brace.get_text(*text) -> Tex/TexText
}
MATH_ENVS = {"align", "align*", "equation", "equation*", "gather", "gather*", "multline",
             "multline*", "eqnarray", "eqnarray*", "displaymath", "math", "flalign",
             "flalign*", "alignat", "alignat*"}

# ---------------------------------------------------------------- math segments of text-mode LaTeX

_ENV_RE = re.compile(r"\\begin\{(" + "|".join(re.escape(e) for e in sorted(MATH_ENVS, key=len, reverse=True))
                     + r")\}(?:\{\d+\})?(.*?)\\end\{\1\}", re.S)


def _skip_group(s: str, i: int) -> int:
    """s[i] == '{' ; return index after the matching '}' (or len(s))."""
    depth = 0
    while i < len(s):
        c = s[i]
        if c == "\\":
            i += 2
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return len(s)


def math_segments(text: str) -> list[tuple[str, str]]:
    """Math segments in text-mode LaTeX: [(segment, how)] with how in
    {'$', '$$', '\\(', '\\[', 'env:<name>', 'ce'}. `\\ce{...}` outside math is returned
    as how='ce' (mhchem chemistry macro typeset in text mode)."""
    out: list[tuple[str, str]] = []
    # environments first, then blank them so $ scanning ignores their contents
    def env_sub(m):
        out.append((m.group(2), "env:" + m.group(1)))
        return " " * len(m.group(0))
    s = _ENV_RE.sub(env_sub, text)
    i, n = 0, len(s)
    while i < n:
        c = s[i]
        if c == "\\":
            nxt = s[i + 1] if i + 1 < n else ""
            if nxt in "([":
                close = "\\)" if nxt == "(" else "\\]"
                j = s.find(close, i + 2)
                if j < 0:
                    break
                out.append((s[i + 2:j], "\\" + nxt))
                i = j + 2
                continue
            if s.startswith("\\ce{", i) or s.startswith("\\ce {", i):
                k = s.index("{", i)
                e = _skip_group(s, k)
                out.append((s[i:e], "ce"))
                i = e
                continue
            i += 2
            continue
        if c == "$":
            if s.startswith("$$", i):
                j = i + 2
                while True:
                    j = s.find("$$", j)
                    if j < 0 or s[j - 1] != "\\":
                        break
                    j += 1
                if j < 0:
                    break
                out.append((s[i + 2:j], "$$"))
                i = j + 2
                continue
            j = i + 1
            while j < n:
                if s[j] == "\\":
                    j += 2
                    continue
                if s[j] == "$":
                    break
                j += 1
            if j >= n:
                break
            out.append((s[i + 1:j], "$"))
            i = j + 1
            continue
        i += 1
    return out


# ---------------------------------------------------------------- AST harvest of scripts

class Skip(Exception):
    def __init__(self, why):
        self.why = why


def literal_str(node: ast.AST) -> str:
    """Value of a string literal / concatenation of literals; raise Skip(reason) otherwise."""
    if isinstance(node, ast.Constant):
        if isinstance(node.value, str):
            return node.value
        raise Skip("non-str-constant")
    if isinstance(node, ast.JoinedStr):
        if all(isinstance(v, ast.Constant) for v in node.values):  # f"..." with no fields
            return "".join(v.value for v in node.values)
        raise Skip("f-string")
    if isinstance(node, ast.BinOp):
        if isinstance(node.op, ast.Add):
            return literal_str(node.left) + literal_str(node.right)
        if isinstance(node.op, ast.Mod):
            raise Skip("%-format")
        raise Skip("non-literal")
    if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and node.func.attr == "format":
        raise Skip(".format")
    if isinstance(node, ast.Starred):
        raise Skip("starred")
    raise Skip("non-literal")


def _callee(node: ast.Call) -> str | None:
    f = node.func
    if isinstance(f, ast.Name):
        return f.id
    if isinstance(f, ast.Attribute):
        return f.attr
    return None


def _kw(node: ast.Call, name: str):
    for k in node.keywords:
        if k.arg == name:
            return k.value
    return None


def harvest_script(src: str, flavor: str):
    """Yield (tex, mode, line, origin) for literal LaTeX in a CE/GL script; mode 'math'|'text'.
    Returns (items, skipped Counter)."""
    tree = ast.parse(src)
    ctors = CE_CTORS if flavor == "ce" else GL_CTORS
    items: list[tuple[str, str, int, str]] = []
    skipped: Counter = Counter()

    def take(nodes, mode, sep, line, origin):
        try:
            parts = [literal_str(a) for a in nodes]
        except Skip as e:
            skipped[e.why] += 1
            return
        if not parts:
            return
        items.append((sep.join(parts), mode, line, origin))

    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        name = _callee(node)
        if name is None:
            continue
        line = node.lineno
        if name in ctors:
            mode, sep = ctors[name]
            sep_node = _kw(node, "arg_separator")
            if sep_node is not None:
                try:
                    sep = literal_str(sep_node)
                except Skip as e:
                    skipped["arg_separator:" + e.why] += 1
                    continue
            env = _kw(node, "tex_environment")
            if mode == "text" and isinstance(env, ast.Constant) and env.value in MATH_ENVS:
                mode = "math"
            args = list(node.args)
            ts = _kw(node, "tex_string")
            if ts is not None and not args:
                args = [ts]
            if mode == "items":
                for a in args:
                    take([a], "text", "", line, name)
            else:
                take(args, mode, sep, line, name)
        elif name in MATH_HELPERS or name in TEXT_HELPERS:
            mode = "math" if name in MATH_HELPERS else "text"
            pos, kws = (MATH_HELPERS if mode == "math" else TEXT_HELPERS)[name]
            if pos == "*":
                if node.args:
                    take(node.args, mode, " " if mode == "math" else "", line, name)
                continue
            for i in pos:
                if i < len(node.args):
                    a = node.args[i]
                    if isinstance(a, ast.Constant) and not isinstance(a.value, str):
                        continue
                    if isinstance(a, ast.Constant) or isinstance(a, (ast.JoinedStr, ast.BinOp)):
                        take([a], mode, "", line, name)
            for k in kws:
                v = _kw(node, k)
                if v is not None and isinstance(v, (ast.Constant, ast.JoinedStr, ast.BinOp)):
                    if isinstance(v, ast.Constant) and not isinstance(v.value, str):
                        continue
                    take([v], mode, "", line, name)
        elif name == "Matrix":
            # CE/GL Matrix: string entries are each typeset as math (element_to_mobject=MathTex/Tex)
            if node.args and isinstance(node.args[0], (ast.List, ast.Tuple)):
                for row in node.args[0].elts:
                    cells = row.elts if isinstance(row, (ast.List, ast.Tuple)) else [row]
                    for c in cells:
                        if isinstance(c, ast.Constant) and isinstance(c.value, str):
                            items.append((c.value, "math", line, "Matrix"))
    return items, skipped


def expand(items):
    """Turn (tex, mode, line, origin) into (math_string, line, extra) records."""
    for tex, mode, line, origin in items:
        if mode == "math":
            yield tex, line, {}
        else:
            for seg, how in math_segments(tex):
                yield seg, line, ({"text_ce": True} if how == "ce" else {})


# ---------------------------------------------------------------- Manim CE Tex cache files

_SPECIAL = re.compile(r"\\special\{dvisvgm:raw <g id='unique\d+'>\}|\\special\{dvisvgm:raw </g>\}")
_PKG = re.compile(r"\\usepackage(?:\[[^\]]*\])?\{([^}]*)\}")
_MACRO = re.compile(r"\\(?:re)?newcommand\*?\{?\\(\w+)|\\def\\(\w+)|\\DeclareMathOperator\*?\{\\(\w+)\}"
                    r"|\\providecommand\*?\{?\\(\w+)")
BASE_PKGS = {"babel", "amsmath", "amssymb"}


def parse_cache_tex(text: str):
    """Return (records, preamble_packages, preamble_macros); records = [(math, line, extra)]."""
    pre, _, rest = text.partition("\\begin{document}")
    body, _, _ = rest.partition("\\end{document}")
    pkgs = []
    for m in _PKG.finditer(pre):
        for p in m.group(1).split(","):
            p = p.strip()
            if p and p not in BASE_PKGS and p not in pkgs:
                pkgs.append(p)
    macros = sorted({next(g for g in m.groups() if g) for m in _MACRO.finditer(pre)})
    base_line = pre.count("\n") + 1
    clean = _SPECIAL.sub("", body)
    m = re.match(r"\s*\\begin\{([a-zA-Z*]+)\}\n?(.*)\\end\{\1\}\s*$", clean, re.S)
    recs = []
    if m and m.group(1) in MATH_ENVS:
        recs.append((m.group(2).strip("\n"), base_line + 1, {}))
    else:
        inner = m.group(2) if m else clean
        for seg, how in math_segments(inner):
            recs.append((seg, base_line + 1, {"text_ce": True} if how == "ce" else {}))
    return recs, pkgs, macros


def walk(root, suffix):
    """Sorted files under root with suffix, following symlinks (owner chapters symlink source/)."""
    import os
    out = []
    for dp, dns, fns in os.walk(root, followlinks=True):
        dns.sort()
        out.extend(os.path.join(dp, f) for f in fns if f.endswith(suffix))
    return sorted(out)


def sha1(b: bytes) -> str:
    return hashlib.sha1(b).hexdigest()


# ---------------------------------------------------------------- corpus aggregation

class Corpus:
    def __init__(self):
        self.e: dict[str, dict] = {}

    def add(self, tex: str, kind: str, source: dict, extra: dict | None = None,
            pkgs=(), macros=(), cache=False):
        key = norm_key(tex)
        if not key:
            return False
        d = self.e.get(key)
        if d is None:
            d = self.e[key] = {"tex": tex, "kinds": [], "sources": [], "occurrences": 0,
                               "occurrences_by_kind": {}}
        if kind not in d["kinds"]:
            d["kinds"].append(kind)
        if len(d["sources"]) < 3 and source not in d["sources"]:
            d["sources"].append(source)
        d["occurrences"] += 1
        d["occurrences_by_kind"][kind] = d["occurrences_by_kind"].get(kind, 0) + 1
        if extra and extra.get("text_ce"):
            d["text_ce"] = True
        if cache:
            # packages/macros present in EVERY cache document that rendered this string
            for k, vals in (("preamble_packages", pkgs), ("preamble_macros", macros)):
                if k not in d:
                    d[k] = list(vals)
                else:
                    d[k] = [v for v in d[k] if v in vals]
        return True

    def write(self, path):
        import json
        rows = sorted(self.e.values(), key=lambda d: (-d["occurrences"], norm_key(d["tex"])))
        with open(path, "w") as f:
            for d in rows:
                d["kinds"].sort()
                for k in ("preamble_packages", "preamble_macros"):
                    if k in d and not d[k]:
                        del d[k]
                f.write(json.dumps(d, ensure_ascii=False) + "\n")
        return rows

    def stats(self):
        out = {}
        for d in self.e.values():
            for k, n in d["occurrences_by_kind"].items():
                s = out.setdefault(k, {"distinct": 0, "occurrences": 0})
                s["distinct"] += 1
                s["occurrences"] += n
        return out
