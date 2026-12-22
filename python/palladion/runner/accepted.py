"""Accepting a lint warning in the script (C8).

A contact lint reports can be intended: a gauge's needle passes over its numerals. The author
says so where the finding points, with the reason:

    needle = P.Line(hub, tip)   # lint: ok TEXT_STRUCK the needle sweeps over the scale

The comment stands on a line of the finding's statement or on the comment lines right above it.
It accepts one finding. A statement that makes several elements (a helper every label comes
from) can have several of one code, and accepting them all would hide the next real one, so the
comment then names the one it means by words of its message (a key, the text, the other line):

    return P.MathTex(tex, key=key)   # lint: ok TEXT_STRUCK[needle] it sweeps over the scale

`[*]` means all of them, now and later. The finding stays in `<stem>.lint.json`, marked `"accepted": "<reason>"`, and is
counted apart. Only warnings are accepted: an error stops the run whatever the script says.

A comment that accepts nothing is itself reported (`ACCEPTANCE_UNUSED`), so none outlives what
it was written for, and so is one with no reason, an unknown code or more than one finding to
choose from (`ACCEPTANCE_INVALID`), which accepts nothing.
"""

from __future__ import annotations

import ast
import io
import re
import sys
import tokenize
from dataclasses import dataclass
from pathlib import Path

_MARK = re.compile(r"#\s*lint:\s*ok\b\s*(?P<code>[A-Za-z0-9_]*)(?:\[(?P<which>[^\]]*)\])?[\s:,-]*(?P<why>.*)$")


@dataclass
class _Comment:
    file: str  # as findings name it
    line: int
    code: str
    which: str | None  # words of the message, "*" for every finding, None for the only one
    why: str
    lines: range  # the findings it speaks of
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


def comments(source: str, file: str) -> list[_Comment]:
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
        out.append(_Comment(file, t.start[0], m["code"], m["which"], m["why"].strip(), _statement(tree, line)))
    return out


def _sources(script: Path, named) -> dict[str, Path]:
    """The files whose comments count, by the name findings give them: the script, the modules it
    imported from its own directory, and any other file a finding names that is there to read."""
    from palladion.generation.lock import relpath

    here = script.resolve().parent
    files = {script.resolve()}
    for module in list(sys.modules.values()):
        f = getattr(module, "__file__", None)
        if isinstance(f, str) and f.endswith(".py") and here in (p := Path(f).resolve()).parents:
            files.add(p)
    out = {relpath(str(f)): f for f in files}
    for name in named:
        if name and name not in out and (p := Path(name)).suffix == ".py" and p.is_file():
            out[name] = p
    return out


def accept(diagnostics: list[dict], script: Path) -> list[dict]:
    """`diagnostics` with the accepted ones marked, and a warning for each comment that accepts
    nothing. A finding is changed only by the mark."""
    from palladion.ir.diagnostics import registry

    marks: list[_Comment] = []
    for name, path in _sources(script, {d.get("file") for d in diagnostics}).items():
        try:
            marks += comments(path.read_text(encoding="utf-8"), name)
        except (OSError, UnicodeDecodeError):
            continue
    codes = registry()

    def problem(m: _Comment) -> str | None:
        if m.code not in codes:
            return f"`# lint: ok {m.code}` names no diagnostic code" if m.code else "`# lint: ok` names no code"
        if codes[m.code].severity != "warning":
            return f"{m.code} is an error, which a comment does not accept"
        return None if m.why else f"`# lint: ok {m.code}` gives no reason"

    accepted: dict[int, str] = {}
    problems = {id(m): why for m in marks if (why := problem(m)) is not None}
    for m in marks:
        if id(m) in problems:
            continue
        hits = [i for i, d in enumerate(diagnostics) if d.get("severity") == "warning" and d["code"] == m.code
                and d.get("file") == m.file and d.get("line") in m.lines
                and (m.which in (None, "*") or m.which in d["message"])]
        if len(hits) > 1 and m.which != "*":
            problems[id(m)] = (f"`# lint: ok {m.code}` could mean {len(hits)} findings here: name one by words of its "
                               f"message, `{m.code}[words]`")
            continue
        m.used = bool(hits)
        accepted.update(dict.fromkeys(hits, m.why))
    out = [{**d, "accepted": accepted[i]} if i in accepted else d for i, d in enumerate(diagnostics)]

    def about(m: _Comment, code: str, message: str) -> dict:
        return {"code": code, "severity": codes[code].severity, "message": message, "fix": codes[code].fix,
                "file": m.file, "line": m.line, "source": "script"}

    for m in marks:
        if id(m) in problems:
            out.append(about(m, "ACCEPTANCE_INVALID", problems[id(m)]))
        elif not m.used:
            out.append(about(m, "ACCEPTANCE_UNUSED", f"`# lint: ok {m.code}` accepts nothing: no such finding here"))
    return out
