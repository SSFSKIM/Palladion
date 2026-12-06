"""Enumerate the source units (Python text + flavor) that harvest and ranking both read.

A unit is a .py file, the code cells of a .ipynb, or a `.. manim::`/code-block example inside
ManimCommunity/manim docstrings and docs (.rst/.md). Files with identical content are yielded
once across all repos. Nothing here imports or executes the code it reads.
"""
from __future__ import annotations

import ast
import json
import os
import re
import subprocess
import textwrap
from collections import Counter
from pathlib import Path

import texextract as tx

S2 = Path(os.environ.get("S2", os.path.expanduser("~/.local/share/palladion-spikes/s2")))
OWNER_ROOT = Path(os.environ.get("OWNER_ROOT", os.path.expanduser("~/.local/share/palladion-manim-ref")))
HERE = Path(__file__).resolve().parent
SKIP_DIRS = {".git", "node_modules", "site-packages", ".venv", "venv", "__pycache__", "media", "build", "dist"}


def read_repos(path=HERE / "repos.txt"):
    return [l.split()[0] for l in Path(path).read_text().splitlines() if l.strip() and not l.lstrip().startswith("#")]


def repo_dir(repo):
    return S2 / "sources" / repo.replace("/", "_")


def repo_sha(repo):
    return subprocess.run(["git", "-C", str(repo_dir(repo)), "rev-parse", "HEAD"],
                          capture_output=True, text=True).stdout.strip()


def _is_library_dir(d: Path) -> bool:
    """A vendored Manim/manimlib package (has mobject/ and animation/ subpackages)."""
    return (d / "mobject").is_dir() and (d / "animation").is_dir()


_DIRECTIVE = re.compile(r"^(\s*)\.\. (manim|code-block|code|testcode|sourcecode)::\s*(\w*)[^\n]*\n", re.M)


def doc_blocks(text: str):
    """(line, code) for each `.. manim::` / python code-block in rst-ish text (docstrings, .rst)."""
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
            yield start + 1, code
        i = j


def md_blocks(text: str):
    for m in re.finditer(r"^```(?:python|py)\s*\n(.*?)^```", text, re.M | re.S):
        yield text[:m.start(1)].count("\n") + 1, m.group(1)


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


def parses(code: str) -> bool:
    try:
        ast.parse(code)
        return True
    except (SyntaxError, ValueError):
        return False


def public_units(repos=None, stats: Counter | None = None):
    """Yield dict(repo, path, line0, flavor, src) for public sources; dedupes identical content."""
    stats = stats if stats is not None else Counter()
    seen = set()
    for repo in repos or read_repos():
        root = repo_dir(repo)
        if not root.is_dir():
            stats["missing_repo"] += 1
            continue
        is_ce_core = repo == "ManimCommunity/manim"
        pending = []   # (rel, line0, src, docsnippet)
        for dp, dns, fns in os.walk(root):
            d = Path(dp)
            dns[:] = sorted(x for x in dns if x not in SKIP_DIRS)
            lib = _is_library_dir(d)
            if lib:
                # library code is not usage; only CE docstring examples are harvested from it
                if not is_ce_core:
                    dns[:] = []
                    continue
            in_lib = is_ce_core and (root / "manim") in [d, *d.parents]
            for fn in sorted(fns):
                f = d / fn
                rel = str(f.relative_to(root))
                try:
                    if fn.endswith(".py"):
                        src = f.read_text(errors="replace")
                        if in_lib:
                            for ln, code in doc_blocks(src):
                                pending.append((rel, ln, code, True))
                        else:
                            pending.append((rel, 0, src, False))
                    elif fn.endswith(".ipynb"):
                        if f.stat().st_size < 20_000_000:
                            pending.append((rel, 0, nb_code(f.read_text(errors="replace")), False))
                    elif is_ce_core and fn.endswith((".rst", ".md")):
                        text = f.read_text(errors="replace")
                        for ln, code in (doc_blocks(text) if fn.endswith(".rst") else md_blocks(text)):
                            pending.append((rel, ln, code, True))
                except OSError:
                    stats["unreadable"] += 1
        flav = Counter()
        classified = []
        for rel, ln, src, doc in pending:
            fl = "ce" if doc else tx.classify(src)
            classified.append((rel, ln, src, doc, fl))
            if fl:
                flav[fl] += 1
        dominant = None
        if flav:
            fl, n = flav.most_common(1)[0]
            if n >= 0.9 * sum(flav.values()):
                dominant = fl
        for rel, ln, src, doc, fl in classified:
            if fl is None:
                # helper module without a manim import: inherit a >=90% dominant repo flavor
                # only if it calls a Tex-ish constructor at all
                if dominant and re.search(r"\b(MathTex|Tex|TexText|TexMobject|TextMobject|OldTex)\s*\(", src):
                    fl = dominant
                    stats["inherited_flavor"] += 1
                else:
                    continue
            h = tx.sha1(src.encode())
            if h in seen:
                stats["dup_content"] += 1
                continue
            seen.add(h)
            if not parses(src):
                stats["syntax_error_" + fl] += 1
                continue
            stats["units_" + fl] += 1
            yield {"repo": repo, "path": rel, "line0": ln, "flavor": fl, "src": src}


def owner_units(stats: Counter | None = None):
    """Owner chapter scripts (<chapter>/source/**.py, symlinks followed), identical content once."""
    stats = stats if stats is not None else Counter()
    seen = set()
    for ch in sorted(p for p in OWNER_ROOT.iterdir() if p.is_dir() and not p.name.startswith("_")):
        sd = ch / "source"
        if not sd.is_dir():
            continue
        for f in map(Path, tx.walk(sd, ".py")):
            if "media" in f.relative_to(sd).parts:
                continue
            src = f.read_text(errors="replace")
            h = tx.sha1(src.encode())
            if h in seen:
                stats["dup_content"] += 1
                continue
            seen.add(h)
            if not parses(src):
                stats["syntax_error"] += 1
                continue
            stats["units"] += 1
            yield {"repo": "palladion-manim-ref", "path": str(f.relative_to(OWNER_ROOT)), "line0": 0,
                   "flavor": tx.classify(src) or "ce", "src": src}
