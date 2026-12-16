"""A refusal's remedy, applied as its message words it, for any test under python/palladion.

A refusal ends with the form that builds. Its test runs the author's call, takes that form out
of the refusal's own text, runs it, and builds what it makes, so the test cannot drift from the
words. Code in a message is a `...` span. It runs as an author's script runs it, after
`from palladion import *`, with the names the message leaves to the author bound (`mob`,
`path`, `tracker`, ...), and its `...`, where the message leaves the arguments to the author,
filled with theirs:

    tracker = ValueTracker(0.4)
    text = refusal(lambda: Square().rotate(tracker.get_value()))
    made = remedy(text, "Square(", args="")             # `Square(..., expression_points=True)`
    now = run(rewrite(text, "Square().rotate(tracker.get_value())"), tracker=tracker)
    builds(made.rotate(tracker.get_value()), now)

Prose a message gives (which object to read instead, which play to move) the test applies by
hand; the code it names comes from here.
"""

from __future__ import annotations

import re
from collections.abc import Callable

import pytest

from palladion.ir.diagnostics import DiagnosticError

AUTHOR = "<author>"  # the file `run` runs code as: a refusal of code run there is sited at it
_OWN_LINE = object()


def refusal(call: Callable[[], object], code: str | type[BaseException] = "MANIM_FORM_UNSUPPORTED", *,
            site: tuple[str, int] | None = _OWN_LINE) -> str:  # type: ignore[assignment]
    """The text of the refusal `call()` raises. `code` is the diagnostic's registry code, and
    the refusal is checked to be sited at `site`, the author's `(file, line)`: by default the
    line `call` is written on, `(AUTHOR, n)` for code `run` runs, None for no check. For a
    refusal that carries no registry code (`UpdaterRefused`), `code` is its type."""
    kind = code if isinstance(code, type) else DiagnosticError
    with pytest.raises(kind) as info:
        call()
    e = info.value
    if not isinstance(code, type):
        assert e.code == code, str(e)
        if site is _OWN_LINE:
            site = (call.__code__.co_filename, call.__code__.co_firstlineno)
        if site is not None:
            assert (e.file, e.line) == site, str(e)
    return str(e)


def span(text: str, start: str) -> str:
    """The code span of `text` that begins with `start`, as the message writes it (one span,
    however often the message repeats it)."""
    found = {s for s in re.findall(r"`([^`]+)`", text) if s.startswith(start)}
    assert len(found) == 1, (start, sorted(found), text)
    return found.pop()


def run(code: str, **names):
    """`code` run as an author's script runs it, at `AUTHOR`'s first line: after
    `from palladion import *`, with `names` bound. An expression gives its value; statements,
    the namespace they leave."""
    ns: dict = {}
    exec("from palladion import *", ns)
    ns.update(names)
    try:
        expression = compile(code, AUTHOR, "eval")
    except SyntaxError:
        exec(compile(code, AUTHOR, "exec"), ns)
        return ns
    return eval(expression, ns)


def remedy(text: str, start: str, *, args: str | None = None, **names):
    """The remedy in `text`'s code span beginning with `start` (`span`), run as written
    (`run`), with `names` bound. Where the span leaves the arguments to the author (`...`),
    `args` is their source: "" for none, which takes the comma after them too."""
    code = span(text, start)
    if args is not None:
        assert "..." in code, code
        code = code.replace("..., ", f"{args}, " if args else "", 1).replace("...", args, 1)
    return run(code, **names)


def rewrite(text: str, source: str) -> str:
    """`source`, the author's code, with each replacement `text` words as "write `new` in place
    of each `old`" made (each `old` must be in it)."""
    pairs = re.findall(r"`([^`]+)` in place of each `([^`]+)`", text)
    assert pairs, text
    for new, old in pairs:
        assert old in source, (old, source)
        source = source.replace(old, new)
    return source


def builds(*mobjects, timeline=None) -> bytes:
    """The wire of a scene holding `mobjects`, its timeline `timeline` (a half-second wait by
    default): what the remedy made builds."""
    from palladion.timeline import Scene, Wait

    scene = Scene(fps=30)
    scene.add(*mobjects)
    scene.timeline = Wait(0.5) if timeline is None else timeline
    wire = scene.to_wire()
    assert wire
    return wire
