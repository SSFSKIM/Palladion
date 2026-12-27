"""Accepting a lint warning in the script (C8).

A contact lint reports can be intended: a gauge's needle passes over its numerals. The author
says so where the finding points, with the reason:

    needle = P.Line(hub, tip)   # lint: ok TEXT_STRUCK the needle sweeps over the scale

The comment stands on a line of the finding's statement or on the comment lines right above it, or at
another statement the finding's message names, `(scene.py:12)`: at the line drawn through a text as well
as at the text.
It accepts one finding. A statement that makes several elements (a helper every label comes
from) can have several of one code, and accepting them all would hide the next real one, so the
comment then names the one it means by words of its message (a key, the text, the other line):

    return P.MathTex(tex, key=key)   # lint: ok TEXT_STRUCK[needle] it sweeps over the scale

`[*]` means all of them, now and later. The finding stays in `<stem>.lint.json`, marked `"accepted": "<reason>"`, and is
counted apart. Only warnings are accepted: an error stops the run whatever the script says.

A comment that accepts nothing is itself reported (`ACCEPTANCE_UNUSED`), so none outlives what
it was written for (but for `FRAME_ALONE`, which an encode finds and lint cannot), and so is one with no reason, an unknown code or more than one finding to
choose from (`ACCEPTANCE_INVALID`), which accepts nothing. In a script of several scenes
(`--scene`), an unused comment outside the scene's own function may be another's, and isn't reported.
"""

from __future__ import annotations

import ast
import io
import os
import re
import sys
import tokenize
from collections.abc import Iterable
from dataclasses import dataclass
from pathlib import Path

_MARK = re.compile(r"#\s*lint:\s*ok\b\s*(?P<code>[A-Za-z0-9_]*)(?:\[(?P<which>[^\]]*)(?P<closed>\])?)?[\s:,-]*(?P<why>.*)$")

OF_A_VIDEO = ("FRAME_ALONE",)  # what only an encode reports

_PLACE = re.compile(r"\(([^()\s/]+\.py):(\d+)\)")  # as lint names another element's


@dataclass
class _Comment:
    file: Path  # resolved
    line: int
    code: str
    which: str | None  # words of the message, "*" for every finding, None for the only one
    why: str
    lines: range  # the findings it speaks of
    named: bool = True  # `[...]`, where given, is closed and holds words
    used: bool = False


def _statement(tree: ast.AST, line: int) -> range:
    """The lines of the innermost simple statement holding `line`, else of the header of the
    innermost block (an `if`, a `def`) that starts there, else the line alone."""
    best = range(line, line + 1)
    for node in ast.walk(tree):
        if not isinstance(node, ast.stmt) or not node.lineno <= line <= node.end_lineno:
            continue
        body = getattr(node, "body", None)
        end = node.end_lineno if not body else max(node.lineno, body[0].lineno - 1)
        if line <= end:
            best = range(node.lineno, end + 1)
    return best


def comments(source: str, file: Path) -> list[_Comment]:
    """Every acceptance comment of a source text. A text Python cannot read has none."""
    try:
        tokens = list(tokenize.generate_tokens(io.StringIO(source).readline))
        tree = ast.parse(source)
    except (SyntaxError, tokenize.TokenError, ValueError):
        return []
    alone = {t.start[0] for t in tokens if t.type == tokenize.COMMENT and not t.line[:t.start[1]].strip()}
    out = []
    for t in tokens:
        m = _MARK.match(t.string) if t.type == tokenize.COMMENT else None
        if not m:
            continue
        line = t.start[0]
        if line in alone:  # on its own: of the first line below that is no comment
            while line in alone:
                line += 1
        out.append(_Comment(file, t.start[0], m["code"], m["which"], m["why"].strip(), _statement(tree, line),
                            m["which"] is None or bool(m["closed"] and m["which"].strip())))
    return out


def _files(diagnostics: list[dict], script: Path) -> tuple[list[Path | None], list[Path]]:
    """The file each finding is in, and the files whose comments count: the script, the modules it
    imported from its own directory, and any other file a finding is in.

    A name alone does not say which file. The package names one from its repository's root
    (`_site_path`), so the script or a module is asked whether that is its name; the builder names
    one from the working directory, or whole."""
    from palladion.core.scene import _site_path

    script = script.resolve()
    folders: dict[str, str] = {}  # each as it really is: of a thousand modules there are some dozens

    def real(file: str) -> str:
        head, tail = os.path.split(file)
        if (at := folders.get(head)) is None:
            at = folders[head] = os.path.realpath(head)
        file = os.path.join(at, tail)
        return os.path.realpath(file) if os.path.islink(file) else file

    modules = [getattr(m, "__file__", None) for m in list(sys.modules.values())]
    loaded = dict.fromkeys([str(script), *(real(f) for f in modules if isinstance(f, str) and f.endswith(".py"))])
    named: dict[str, list[str]] = {}
    for f in loaded:
        named.setdefault(os.path.basename(f).casefold(), []).append(f)

    def locate(name: str | None, builder: bool) -> Path | None:
        if not name:
            return None
        if not builder:
            for f in named.get(Path(name).name.casefold(), ()):
                if _site_path(f) == name:
                    return Path(f)
        p = Path(name)
        return p.resolve() if p.suffix == ".py" and p.is_file() else None

    found = {key: locate(*key) for key in {(d.get("file"), d.get("source") == "builder") for d in diagnostics}}
    where = [found[d.get("file"), d.get("source") == "builder"] for d in diagnostics]
    beside = os.path.join(script.parent, "")
    own = [Path(f) for f in loaded if f == str(script) or f.startswith(beside)]
    return where, list(dict.fromkeys([*own, *(f for f in where if f)]))


def accepted_of_a_video(diagnostics: list[dict], scripts: Iterable[Path]) -> list[dict]:
    """Of all an encode said, what it found of its video (`OF_A_VIDEO`), each marked that one of the scripts of its shots
    accepts: its own, or that of a module, which any of them may. What the scripts' other comments accept is lint's to find."""
    from palladion.core.scene import _site_path

    found = [d for d in diagnostics if d["code"] in OF_A_VIDEO]
    names = {s: _site_path(str(s.resolve())) for s in scripts} if found else {}
    for script, name in names.items():
        others = set(names.values()) - {name}
        its = [k for k, d in enumerate(found) if "accepted" not in d and d.get("file") not in others]
        for k, marked in zip(its, accept([found[k] for k in its], script)):
            found[k] = marked
    return found


def accept(diagnostics: list[dict], script: Path, own: tuple[Path, range] | None = None) -> list[dict]:
    """`diagnostics` with the accepted ones marked, and a warning for each comment that accepts
    nothing. A finding is changed only by the mark. `own`: the file and
    the lines that are the scene's, in a script of several."""
    from palladion.core.scene import _site_path
    from palladion.ir.diagnostics import registry

    where, sources = _files(diagnostics, script)
    marks: list[_Comment] = []
    for path in sources:
        try:
            marks += comments(path.read_text(encoding="utf-8"), path)
        except (OSError, UnicodeDecodeError):
            continue
    codes = registry()

    def problem(m: _Comment) -> str | None:
        if m.code not in codes:
            return f"`# lint: ok {m.code}` names no diagnostic code" if m.code else "`# lint: ok` names no code"
        if codes[m.code].severity != "warning":
            return f"{m.code} is an error, which a comment does not accept"
        if not m.named:
            return f"`# lint: ok {m.code}[` names no finding: write words of its message and close the bracket, `{m.code}[words]`"
        return None if m.why else f"`# lint: ok {m.code}` gives no reason"

    def told_of(m: _Comment) -> list[int]:
        """The warnings of its code that stand at the comment's statement; where none does, those whose message names it."""
        mine = [i for i, d in enumerate(diagnostics) if d.get("severity") == "warning" and d["code"] == m.code]
        return [i for i in mine if where[i] == m.file and diagnostics[i].get("line") in m.lines] or \
               [i for i in mine if any(name == m.file.name and int(line) in m.lines
                                       for name, line in _PLACE.findall(diagnostics[i]["message"]))]

    accepted: dict[int, str] = {}
    problems = {id(m): why for m in marks if (why := problem(m)) is not None}
    for m in marks:
        if id(m) in problems:
            continue
        hits = [i for i in told_of(m) if m.which in (None, "*") or m.which in diagnostics[i]["message"]]
        if len(hits) > 1 and m.which != "*":
            problems[id(m)] = (f"`# lint: ok {m.code}` could mean {len(hits)} findings here: name one by words of its "
                               f"message, `{m.code}[words]`")
            continue
        m.used = bool(hits)
        accepted.update(dict.fromkeys(hits, m.why))
    out = [{**d, "accepted": accepted[i]} if i in accepted else d for i, d in enumerate(diagnostics)]

    def about(m: _Comment, code: str, message: str) -> dict:
        return {"code": code, "severity": codes[code].severity, "message": message, "fix": codes[code].fix,
                "file": _site_path(str(m.file)), "line": m.line, "source": "script"}

    for m in marks:
        if id(m) in problems:
            out.append(about(m, "ACCEPTANCE_INVALID", problems[id(m)]))
        elif not m.used and m.code not in OF_A_VIDEO and (own is None or m.file == own[0] and m.line in own[1]):
            others = list(dict.fromkeys(f"{Path(d['file']).name}:{d['line']}" for i, d in enumerate(diagnostics)
                                        if d["code"] == m.code and i not in accepted and d.get("file") and d.get("line")))
            why = "no such finding here"
            if told_of(m):
                why = f"no {m.code} of this statement has the words \"{m.which}\" in its message"
            elif others:
                why += (f". {m.code} is reported at {', '.join(others[:3])}{' and elsewhere' * (len(others) > 3)}: "
                        "move the comment there only if it was written for that")
            out.append(about(m, "ACCEPTANCE_UNUSED", f"`# lint: ok {m.code}` accepts nothing: {why}"))
    return out
