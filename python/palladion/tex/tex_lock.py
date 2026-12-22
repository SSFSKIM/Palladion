"""`engine="tex"`'s seam to the scene's lock (V6 M5; the entry is C6-D7's `tex` kind).

A request is C6's: the TeX source exactly as TeX is given it, the preamble (document class
and packages), the template (one page with a literal ``%s`` slot, its environment included,
``\\begin{document}`` and ``\\end{document}`` excluded) and the tools' arguments, which are
this module's constants. ``lookup`` answers from the lock and the blob store and never runs a
tool; ``materialize`` binds every cold request at an explicit build.

Each cold request is compiled as its own document (``latex``, then ``dvisvgm``), several at
a time. *Why not one document with a page per equation:* Manim's default preamble
(``\\documentclass[preview]{standalone}``) makes one page of the whole body, so no page split
works for every class; and where pages do split, a page's SVG names its glyphs by the DVI's
font numbers, which depend on the equations set before it (``g1-100`` beside others, ``g0-100``
alone; measured with TeX Live 2026 and dvisvgm 3.6), so a batched binding's bytes would depend
on which equations happened to be cold together. One document per request gives the bytes of the request alone, and shares no counter or macro between equations.

Tool names and flags are not taken from a lock entry or request: a request must equal
what ``make_request`` makes, and the tools are found by an explicit directory, then ``PATH``,
then ``/Library/TeX/texbin`` on macOS.
"""

from __future__ import annotations

import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Callable, Iterable

from palladion_materializer.codes import LOCK_BLOB_MISMATCH, LOCK_INVALID, MaterializerError
from palladion_materializer.formats import LockDirectory, read_tex, tex_key, write_tex
from palladion_materializer.formats.lockfile import FORMAT, validate_header

COMPILER_ARGUMENTS = ("latex", "-interaction=batchmode", "-halt-on-error", "-no-shell-escape")
DVISVGM_ARGUMENTS = ("--no-fonts", "--no-styles", "--exact-bbox", "--precision=6")
BY = "c3:tex"
MAX_CONCURRENT = 4
TOOL_TIMEOUT_S = 120
_SLOT = "%s"
_DEFAULT_DIRS = ("/Library/TeX/texbin",) if sys.platform == "darwin" else ()
_JOB = "equation"
_LOST_CHAR = re.compile(r"^Missing character: There is no .*$", re.MULTILINE)


class TexUnavailable(RuntimeError):
    """A cold request needs ``latex`` or ``dvisvgm`` and the tool is not found."""


class TexFailure(RuntimeError):
    """A request is malformed, or TeX did not make exactly one page of SVG for it."""


# --- requests ---------------------------------------------------------------------------


def _arguments() -> dict:
    return {"compiler": list(COMPILER_ARGUMENTS), "dvisvgm": list(DVISVGM_ARGUMENTS)}


def make_request(source: str, preamble: str, template: str) -> dict:
    """The canonical C6 request for one equation; ``TexFailure`` if the parts cannot make one page."""
    for name, value in (("source", source), ("preamble", preamble), ("template", template)):
        if not isinstance(value, str):
            raise TexFailure(f"tex request: {name} is {type(value).__name__}, not str")
    if not source:
        raise TexFailure("tex request: the source is empty")
    if template.count(_SLOT) != 1:
        raise TexFailure(f"tex request: the template holds {template.count(_SLOT)} '%s' slots, not one: {template!r}")
    for name, value in (("source", source), ("preamble", preamble), ("template", template)):
        for marker in ("\\begin{document}", "\\end{document}"):
            if marker in value:
                raise TexFailure(f"tex request: the {name} holds {marker}, which this module writes")
    return {"source": source, "preamble": preamble, "template": template, "arguments": _arguments()}


def _checked(request) -> dict:
    """``request`` if it is exactly what ``make_request`` makes of its parts; ``TexFailure`` otherwise."""
    if not isinstance(request, dict) or set(request) != {"source", "preamble", "template", "arguments"}:
        raise TexFailure(f"tex request: not a request made by make_request: {request!r}")
    made = make_request(request["source"], request["preamble"], request["template"])
    if request != made:
        raise TexFailure(f"tex request: arguments are not this module's: {request['arguments']!r}")
    return request


def _document(request: dict) -> str:
    body = request["template"].replace(_SLOT, request["source"], 1)
    return f"{request['preamble']}\n\\begin{{document}}\n{body}\n\\end{{document}}\n"


# --- lookup -----------------------------------------------------------------------------


def lookup(lock_dir: str | os.PathLike[str], store, request: dict) -> bytes | None:
    """The bound SVG of ``request``, or ``None`` when the lock has no entry for it.

    Runs nothing. A lock or entry that is not valid is ``LOCK_INVALID``; a blob not in the
    store is ``LOCK_BLOB_MISSING``, and one whose bytes are not its size and digest is
    ``LOCK_BLOB_MISMATCH`` (``MaterializerError``).
    """
    entry = read_tex(lock_dir, _checked(request), store)
    if entry is None:
        return None
    path = store.check(entry["blob"], size=entry["size"])
    data = path.read_bytes()
    if len(data) != entry["size"] or "sha256:" + hashlib.sha256(data).hexdigest() != entry["blob"]:
        raise MaterializerError(LOCK_BLOB_MISMATCH, f"{entry['blob']} does not match its digest", str(path))
    return data


# --- the tools --------------------------------------------------------------------------


def find_tools(texbin: str | os.PathLike[str] | None = None) -> dict[str, Path]:
    """``{"latex": path, "dvisvgm": path}``: from ``texbin`` if given (and only there), else
    ``PATH``, else the platform's default directory; ``TexUnavailable`` naming what is missing.
    Paths are absolute (a relative ``texbin`` or ``PATH`` entry is made so against the current
    directory) with symlinks kept: the tool's name is part of how it runs."""
    found, missing = {}, []
    for name in ("latex", "dvisvgm"):
        if texbin is not None:
            hit = shutil.which(name, path=str(texbin))
        else:
            hit = shutil.which(name) or next(
                (h for d in _DEFAULT_DIRS if (h := shutil.which(name, path=d))), None)
        if hit:
            # absolute before any scratch chdir; abspath, not resolve: latex is a symlink to pdftex
            # and TeX picks its format from the name it is started as
            found[name] = Path(os.path.abspath(hit))
        else:
            missing.append(name)
    if missing:
        where = f"in {texbin}" if texbin is not None else "on PATH or in " + (", ".join(_DEFAULT_DIRS) or "no default directory")
        raise TexUnavailable(f"engine='tex' needs {' and '.join(missing)}, not found {where}")
    return found


def _environment(tools: dict[str, Path]) -> dict[str, str]:
    env = dict(os.environ)
    dirs = list(dict.fromkeys(str(p.parent) for p in tools.values()))
    env["PATH"] = os.pathsep.join(dirs + [env.get("PATH", "")])  # latex's own helpers (mktextfm) beside it
    env["openout_any"] = "p"   # TeX writes only below the scratch directory
    env["shell_escape"] = "f"
    env.pop("TEXMFOUTPUT", None)
    return env


def _run(argv: list[str], cwd: Path, env: dict[str, str]) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(argv, cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=TOOL_TIMEOUT_S)
    except subprocess.TimeoutExpired as e:
        raise TexFailure(f"{Path(argv[0]).name} ran past {TOOL_TIMEOUT_S} s") from e
    except OSError as e:
        raise TexUnavailable(f"{argv[0]} could not be started: {e}") from e


def _toolchain(tools: dict[str, Path], env: dict[str, str]) -> dict[str, str]:
    versions = {}
    for name, path in tools.items():
        out = _run([str(path), "--version"], Path.cwd(), env).stdout.decode("utf-8", "replace")
        versions[name] = out.splitlines()[0].strip() if out.strip() else ""
    return versions


def _dvi_pages(data: bytes) -> int:
    """The page count a DVI file's postamble states; ``TexFailure`` if it cannot be read."""
    end = len(data)
    while end > 0 and data[end - 1] == 223:
        end -= 1
    if end < 6 or data[end - 6] != 249:
        raise TexFailure("latex wrote a DVI file with no readable postamble")
    (post,) = struct.unpack(">I", data[end - 5:end - 1])
    if post + 29 > len(data) or data[post] != 248:
        raise TexFailure("latex wrote a DVI file with no readable postamble")
    return struct.unpack(">H", data[post + 27:post + 29])[0]


def _log_excerpt(path: Path, limit: int = 12) -> str:
    try:
        lines = path.read_text("utf-8", "replace").splitlines()
    except OSError:
        return ""
    at = next((i for i, line in enumerate(lines) if line.startswith("!")), None)
    return "\n".join(lines[at:at + limit] if at is not None else lines[-limit:])


def _lost_characters(log: Path) -> list[str]:
    """The ``Missing character: There is no ...`` lines of a latex log; ``TexFailure`` if it cannot be read
    (a log that cannot be checked is not evidence of a complete page)."""
    try:
        text = log.read_text("utf-8", "replace")
    except OSError as e:
        raise TexFailure(f"latex left no readable log to check for missing characters: {e}") from e
    return [m.group().strip() for m in _LOST_CHAR.finditer(text)]


def _compile_one(request: dict, tools: dict[str, Path], env: dict[str, str]) -> bytes:
    """One request's own document through latex and dvisvgm in a private scratch directory."""
    scratch = Path(tempfile.mkdtemp(prefix="palladion-tex-"))  # mode 0700
    try:
        (scratch / f"{_JOB}.tex").write_text(_document(request), encoding="utf-8")
        done = _run([str(tools["latex"]), *COMPILER_ARGUMENTS[1:], f"{_JOB}.tex"], scratch, env)
        dvi = scratch / f"{_JOB}.dvi"
        if done.returncode != 0 or not dvi.is_file():
            excerpt = _log_excerpt(scratch / f"{_JOB}.log") or done.stdout.decode("utf-8", "replace")[-800:]
            raise TexFailure(f"latex failed (exit {done.returncode}):\n{excerpt}")
        lost = _lost_characters(scratch / f"{_JOB}.log")
        if lost:  # latex exits 0 and writes a DVI with the glyph left out: a wrong equation, not a failure to retry
            raise TexFailure("latex dropped characters its font lacks (partial output):\n" + "\n".join(lost[:6]))
        pages = _dvi_pages(dvi.read_bytes())
        if pages != 1:
            raise TexFailure(f"latex made {pages} pages, not one: which is the equation is ambiguous")
        svg = scratch / f"{_JOB}.svg"
        done = _run([str(tools["dvisvgm"]), *DVISVGM_ARGUMENTS, "-o", svg.name, dvi.name], scratch, env)
        said = done.stdout.decode("utf-8", "replace")
        if done.returncode != 0 or not svg.is_file():
            raise TexFailure(f"dvisvgm failed (exit {done.returncode}):\n{said[-800:]}")
        bad = [line.strip() for line in said.splitlines()
               if "ERROR" in line or ("WARNING" in line and ("font" in line.lower() or "glyph" in line.lower()))]
        if bad:  # outlines dropped silently would bind a wrong equation
            raise TexFailure("dvisvgm: " + "; ".join(bad))
        return svg.read_bytes()
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


# --- materialize ------------------------------------------------------------------------


def materialize(
    lock_dir: str | os.PathLike[str],
    store,
    project: str,
    scene: str,
    requests: Iterable[dict],
    *,
    validate: Callable[[str, bytes], object],
    texbin: str | os.PathLike[str] | None = None,
) -> dict[str, bytes]:
    """Every request's SVG, keyed by its C6 ``tex_key``; TeX runs only for requests the lock lacks.

    A bound request stands without finding or running TeX. Cold ones are compiled (at most
    ``MAX_CONCURRENT`` at a time), checked by ``validate(key, data)`` (which raises, or returns ``False``, for
    bytes the caller cannot decode), put in ``store`` and bound create-only; when another writer
    bound the key first, its blob is returned. Requests that fail leave the others bound and
    raise one ``TexFailure`` naming each. ``MaterializerError`` for a lock that is invalid or
    another scene's, or a bound blob that is missing or wrong; ``TexUnavailable`` if a cold
    request has no tools.
    """
    unique: dict[str, dict] = {}
    for request in requests:
        unique.setdefault(tex_key(_checked(request)), request)
    validate_header({"format": FORMAT, "project": project, "scene": scene})
    lock = LockDirectory(lock_dir)
    if lock.path.exists() or lock.path.is_symlink():
        current = lock.header()
        if (current["project"], current["scene"]) != (project, scene):
            raise MaterializerError(LOCK_INVALID, f"lock directory is for {current['project']}/{current['scene']}, "
                                                  f"not {project}/{scene}", str(lock.header_path))

    result: dict[str, bytes] = {}
    cold: dict[str, dict] = {}
    for key, request in unique.items():
        data = lookup(lock_dir, store, request)
        if data is None:
            cold[key] = request
        else:
            result[key] = data
    if not cold:
        return result

    tools = find_tools(texbin)
    env = _environment(tools)
    toolchain = _toolchain(tools, env)
    failures: list[str] = []

    def one(item):
        key, request = item
        try:
            data = _compile_one(request, tools, env)
            try:
                verdict = validate(key, data)
            except Exception as e:
                raise TexFailure(f"the SVG does not decode: {e}") from e
            if verdict is False:
                raise TexFailure("the SVG does not decode")
            return key, data, None
        except TexFailure as e:
            return key, None, e

    with ThreadPoolExecutor(max_workers=min(MAX_CONCURRENT, len(cold))) as pool:
        outcomes = list(pool.map(one, cold.items()))

    for key, data, error in outcomes:
        if error is not None:
            failures.append(f"{key} (source {cold[key]['source']!r}): {error}")
            continue
        blob = store.put_bytes(data)
        entry = write_tex(lock_dir, project, scene, cold[key], blob, len(data), toolchain, BY)
        result[key] = data if entry["blob"] == blob else lookup(lock_dir, store, cold[key])
    if failures:
        raise TexFailure(f"engine='tex': {len(failures)} of {len(cold)} equations did not typeset:\n"
                         + "\n".join(failures))
    return result
