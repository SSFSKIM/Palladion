"""Where a slow script's time goes, by its own functions: for the author who waits for it after every edit.

A second thread looks at the script's main one twenty times a second, from `import palladion` until the scene is
handed to the build. It weighs each look by the time since the last, so a long call into NumPy counts whole. The
run says what it saw when that took more than `SLOW` seconds, and its report has the same (`builder.where`):

    palladion: the script took 33.1 s before the build:
        28.2 s  liquid (scene.py:169), 20.3 at line 201
         3.7 s  envelope (scene.py:434)

A function's seconds hold what it calls. Library code, the SDK's included, counts for the script's function that
called it. This module uses the standard library alone.
"""

from __future__ import annotations

import _thread
import os
import sys
import threading
import time
from pathlib import Path

SLOW = 5.0  # seconds
EVERY = 0.05
_SDK = str(Path(__file__).resolve().parents[1]) + os.sep
_LIBRARY = os.path.dirname(os.__file__) + os.sep
_RUN = _SDK + os.path.join("runner", "__init__.py")


def of_the_author(file: str) -> bool:
    """Whether code of this file is the author's: not Python's own, nor an installed package's or the SDK's."""
    return not (file.startswith(("<", _SDK, _LIBRARY)) or f"{os.sep}site-packages{os.sep}" in file
                or f"{os.sep}dist-packages{os.sep}" in file)


class _Node:
    """A function where it was called from: its seconds with all it calls, and those spent at each of its lines."""

    def __init__(self):
        self.seconds, self.calls, self.lines = 0.0, {}, {}


class Watch:
    def __init__(self):
        self.root, self.last, self.going = _Node(), time.perf_counter(), True
        self._authors = {}
        self._main = threading.main_thread().ident
        # Not `threading`'s: a script that counts its threads has as many as it made.
        _thread.start_new_thread(self._looks, ())

    def _looks(self) -> None:
        while self.going:
            time.sleep(max(EVERY, self.root.seconds / 1000))
            frame = sys._current_frames().get(self._main) if self.going else None
            if frame is not None:
                self.look(frame)
                frame = None  # else what a function held would outlive it until the next look

    def look(self, frame) -> None:
        now = time.perf_counter()
        spent, self.last = now - self.last, now
        path, module, running = [], None, False
        while frame is not None:
            code = frame.f_code
            mine = self._authors.get(code.co_filename)
            if mine is None:
                mine = self._authors[code.co_filename] = of_the_author(code.co_filename)
            if mine:
                name = code.co_name
                if name == "<module>":
                    module = module or (code, frame.f_lineno)
                elif not name.startswith("<") or name == "<lambda>":  # a comprehension is its function's
                    path.append((code, frame.f_lineno))
            elif code.co_name == "run" and code.co_filename == _RUN:
                running = True  # what called it is the script's last line
                break
            frame = frame.f_back
        self.root.seconds += spent
        node, seen = self.root, set()
        for code, line in reversed(path or [module or (None, 0)]):
            if code in seen:  # a recursion is its first call
                continue
            seen.add(code)
            node = node.calls.setdefault((code, running and code is None), _Node())
            node.seconds += spent
            at = line
        node.lines[at] = node.lines.get(at, 0.0) + spent

    def end(self) -> list[dict]:
        """Stops looking. The functions that took the time, each followed by those it called: a row for each."""
        self.going = False
        rows, total = [], self.root.seconds
        if total <= SLOW:
            return rows
        least = max(1.0, total / 10)

        def tell(node: _Node, depth: int) -> None:
            for (code, _), n in sorted(node.calls.items(), key=lambda kv: -kv[1].seconds):
                if n.seconds < least or len(rows) == 8:
                    return
                row = {"seconds": round(n.seconds, 2), "depth": depth}
                if code is None:
                    row["function"] = "palladion.run, compiling the scene"
                else:
                    file = os.path.basename(code.co_filename)
                    whole = code.co_name == "<module>"
                    row["function"] = f"{file}'s own lines" if whole else code.co_qualname.replace("<locals>.", "")
                    if not whole:
                        row["at"] = f"{file}:{code.co_firstlineno}"
                    line, seconds = max(n.lines.items(), key=lambda kv: kv[1], default=(0, 0.0))
                    if seconds >= max(least, sum(n.lines.values()) / 2):
                        row["line"], row["line_seconds"] = line, round(seconds, 2)
                rows.append(row)
                if depth < 2:
                    tell(n, depth + 1)

        tell(self.root, 0)
        return rows


_watch: Watch | None = None


def begin() -> None:
    """Begins to look, or begins again: what was seen so far is forgotten."""
    global _watch
    if _watch is not None:
        _watch.going = False
    _watch = Watch()


def end(hint: str = "") -> dict:
    """Stops looking, and says where the time went if it was long, with `hint` where a function of the author's took it:
    the report's `builder.where`, or nothing."""
    global _watch
    watch, _watch = _watch, None
    rows = watch.end() if watch is not None else []
    if not rows:
        return {}
    lines = [f"palladion: the script took {watch.root.seconds:.1f} s before the build:", *map(_line, rows)]
    if hint and any("at" in row for row in rows):
        lines.append(hint)
    print("\n".join(lines), file=sys.stderr, flush=True)
    return {"where": rows}


def _line(row: dict) -> str:
    text = f"{row['seconds']:8.1f} s  {'  ' * row['depth']}{row['function']}"
    if "at" in row:
        text += f" ({row['at']})"
    if "line" in row:
        text += f", {row['line_seconds']:.1f} at line {row['line']}"
    return text
