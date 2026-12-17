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

import json
import os
import re
import subprocess
import tempfile
from collections.abc import Callable
from pathlib import Path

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


BUILT = "built"
VALIDATED = "validated; its bake is unproved"  # see `native`


def builds(*mobjects, timeline=None, untypeset: bool = False) -> str:
    """`native`'s outcome for the wire of a scene holding `mobjects`, its timeline `timeline`
    (a half-second wait by default): what the remedy made builds."""
    from palladion.timeline import Scene, Wait

    scene = Scene(fps=30)
    scene.add(*mobjects)
    scene.timeline = Wait(0.5) if timeline is None else timeline
    return native(scene.to_wire(), untypeset=untypeset)


def native(wire: bytes, *, untypeset: bool = False) -> str:
    """`wire`, built by `pld-ir build`, whose validator holds what the SDK's writer does not
    (the binding-time sink checks, a read's frame among the node's ancestors). Its outcome is
    BUILT, VALIDATED, or a failed test where the engine refuses the wire. Without a `pld-ir`
    (PALLADION_PLD_IR, else this checkout's release build) the build is unproved, and the test
    skips saying so, never passing on the written wire alone; under PALLADION_REQUIRE_PLD_IR=1
    it fails instead.

    VALIDATED is a scene with text. Text is typeset by the daemon's build, which `pld-ir build`
    does not run, so a scene whose text the bake stage evaluates is refused there as built
    without typesetting. The validate stage runs before the bake and ends the build on any
    refusal of its own, so a build whose every refusal is exactly that one passed validation.
    Its bake is unproved here, the text's and every other refusal the bake would make once the
    scene evaluator exists (a morph's endpoints, a glyph's choice): the parity grid builds text
    through the daemon.
    It is an outcome only where the test asks for it (`untypeset=True`) and then asserts it, so
    no reader takes it for a whole build; anywhere else it fails, saying so."""
    assert wire
    exe = os.path.abspath(os.environ.get("PALLADION_PLD_IR") or str(
        Path(__file__).resolve().parents[4] / "build" / "release" / "cpp" / "ir" / "pld-ir"))
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("the remedy's wire is written, but its build is unproved: no pld-ir (build the release "
                    "preset, or set PALLADION_PLD_IR)")
    with tempfile.TemporaryDirectory() as d:
        src, out = Path(d) / "scene.wire", Path(d) / "scene.pldn"
        src.write_bytes(wire)
        built = subprocess.run([exe, "build", str(src), "-o", str(out)], capture_output=True, text=True)
        written = out.is_file() and out.stat().st_size > 0
    if built.returncode == 0 and written:
        return BUILT
    refused = [ln for ln in built.stderr.splitlines() if ln.strip()]
    if built.returncode != 0 and refused and all(_untypeset(ln) for ln in refused):
        assert untypeset, ("the remedy's wire passed validation, and its bake is unproved here: pld-ir does "
                           "not typeset (the daemon's build does). Ask for that outcome with untypeset=True and "
                           f"assert VALIDATED: {built.stderr.strip()}")
        return VALIDATED
    raise AssertionError(f"the remedy's wire does not build: {built.stderr.strip()}")


# The one refusal VALIDATED tolerates: the bake stage's, of text it evaluates untypeset, as the
# scene evaluator words it (cpp/eval/src/scene.cpp, glyph_nodes.cpp), and nothing else of that code.
# The node's name is the evaluator's (its type name and its key, either free text); the whole
# message must be that name and exactly one of the two reasons, so text after them is not taken.
_UNTYPESET = re.compile(r"(?s:.+) \(node \d+\): (no typeset result; the package was built without typesetting its text"
                        r"|(no|its alternate \d+'s item is no) typeset item; the package was built without "
                        r"typesetting its parent by items)")


def _untypeset(line: str) -> bool:
    """The refusal VALIDATED tolerates (`_UNTYPESET`), and only that."""
    try:
        d = json.loads(line)
    except ValueError:
        return False
    return d.get("code") == "PACKAGE_INVALID" and _UNTYPESET.fullmatch(d.get("message", "")) is not None
