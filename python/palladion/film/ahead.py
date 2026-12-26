"""The film's video, begun before every scene has run.

Most runs of a film follow an edit to one scene. The others run too, each time, since only that says
what they make; but what they make is most likely what they made last time, and their packages are
still there. So the scenes that an edit seems to have touched run first, and once they are built the
video is made of their new packages and the others' last ones, while those run beside it. It gets its
name only when every scene has ended well and the film they make is, to the byte of its film file, the
one the video was made of. Otherwise it is thrown away and made of the right one, which finds in the
chunk store whatever the two have in common.

`touched` is a guess, and nothing but time depends on it: a scene is taken for unchanged when no Python
file it had loaded is newer than its last run, nor the SDK, and the film gives it the same look and light. In a file
that holds several scenes, as functions, it is one whose own text is as it was, and that of the functions
it names.
"""

from __future__ import annotations

import ast
import contextlib
import glob
import json
import os
import re
import sys
import time
from pathlib import Path

from palladion.film import Film
from palladion.runner import FILM_FINISH, FILM_LIGHT, FILM_LOOK

LOADED = ".loaded.json"  # in a scene's output directory: `note`'s
SDK = Path(__file__).resolve().parents[2]  # and the materializer


def note(out: Path, script: Path, seconds: float) -> None:
    """Written by a scene of a film with a video, as its run ends: the script and what it imported, but for the SDK and the
    installed packages, and when it started, `seconds` ago."""
    skipped = tuple({os.path.join(os.path.realpath(p), "") for p in (sys.prefix, sys.base_prefix, SDK)})
    files = {os.path.realpath(f) for m in list(sys.modules.values()) if isinstance(f := getattr(m, "__file__", None), str)}
    files = {str(script), *(f for f in files if not f.startswith(skipped))}
    since = time.time_ns() - int((seconds + .05) * 1e9)  # a file system's clock runs up to a tick behind this one
    text = json.dumps({"since": since, "files": sorted(files), "look": os.environ.get(FILM_LOOK, ""),
                       "finish": os.environ.get(FILM_FINISH, ""), "light": os.environ.get(FILM_LIGHT, "")})
    try:
        (out / LOADED).write_text(text)
    except OSError:
        pass  # then its scene runs first the next time


def _stamp(path) -> float:
    """When the file last changed; infinitely late for one that is gone."""
    try:
        s = os.stat(path)
    except OSError:
        return float("inf")
    return max(s.st_mtime_ns, s.st_ctime_ns)


def _newest(directory: Path) -> float:
    return max((_stamp(os.path.join(d, f)) for d, _, files in os.walk(directory) if not d.endswith("tests")
                for f in files if f.endswith(".py")), default=0)


def _parts(text: str) -> tuple[dict[str, str], str]:
    """A file's functions and classes by name, and the rest of its statements but for the film's list and passages."""
    lines, named, rest = text.splitlines(keepends=True), {}, []
    for node in ast.parse(text).body:
        first = min([node.lineno, *(d.lineno for d in getattr(node, "decorator_list", ()))])
        part = "".join(lines[first - 1:node.end_lineno])
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
            named[node.name] = part
        elif not re.search(r"\b(Film|Dissolve|FadeThrough)\(", part) and not part.startswith("if __name__"):
            rest.append(part)
    return named, "".join(rest)


def _touched_here(before: str, now: str, names: set[str]) -> set[str]:
    """Of the functions `names` of one file, those an edit of it from `before` to `now` seems to change."""
    (old, old_rest), (new, new_rest) = _parts(before), _parts(now)
    if old_rest != new_rest:
        return names
    reached = {n for n in new if new[n] != old.get(n)} | (old.keys() - new.keys())
    words = {n: set(re.findall(r"\w+", text)) for n, text in new.items()}
    while more := {n for n in words.keys() - reached if words[n] & reached}:
        reached |= more
    return {n for n in names if n in reached or n not in new}


def _kept_text(out: Path, script: Path) -> Path:
    return out / f".{script.stem}.last.py"


def touched(film: Film, script: Path, out: Path, daemon: Path) -> set[str]:
    """The scenes that seem to have changed since their last runs, as `out` has those."""
    stamps: dict[str, float] = {}
    here = os.path.realpath(script)
    engine = max(_newest(SDK), _stamp(daemon))
    found, moved = set(), set()
    for name, shot in film.scenes.items():
        try:
            loaded = json.loads((out / name / LOADED).read_text())
            since, files, given = loaded["since"], loaded["files"], tuple(loaded[k] for k in ("look", "finish", "light"))
        except (OSError, ValueError, KeyError):
            found.add(name)
            continue
        own = here if shot.path is None else os.path.realpath(os.path.join(script.parent, shot.path))
        newer = {f for f in files if stamps.setdefault(f, _stamp(f)) > since}
        if own not in files or engine > since or given != (film.look or "", film.finish, film.light or "") or newer - {here}:
            found.add(name)
        elif newer:
            moved.add(name)
    if moved:
        try:
            before = _kept_text(out, script).read_text()
            calls = {n: getattr(film.scenes[n].call, "__name__", "") for n in moved}
            here = _touched_here(before, text_of(script), set(calls.values()))
        except (OSError, ValueError, SyntaxError):
            return found | moved
        found |= {n for n, call in calls.items() if call in here}
    return found


def sweep(out: Path, stem: str) -> None:
    """Removes the hidden film files of runs that were killed a day ago or longer."""
    for f in out.glob(f".{glob.escape(stem)}.*.film.json"):
        with contextlib.suppress(OSError):
            if f.name[len(stem) + 2:-len(".film.json")].isdecimal() and f.stat().st_mtime < time.time() - 86_400:
                f.unlink()


def text_of(script: Path) -> str:
    try:
        return script.read_text()
    except (OSError, ValueError):
        return ""


def keep_text(out: Path, script: Path, text: str) -> None:
    """The film's script as this run's scenes had it, once they have run, for the next run's `touched`."""
    try:
        _kept_text(out, script).write_text(text)
    except OSError:
        pass
