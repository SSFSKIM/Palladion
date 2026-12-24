"""Where a slow script's time goes, by its own functions: for the author who waits for it after every edit.

A second thread looks at the script's main one twenty times a second, from `import palladion` until the scene is
handed to the build. It weighs each look by the time since the last, so a long call into NumPy counts whole. The
run says what it saw when that took more than `SLOW` seconds, and its report has the same (`builder.where`):

    palladion: the script took 33.1 s before the build:
        28.2 s  liquid (scene.py:169), 20.3 at line 201
         3.7 s  envelope (scene.py:434)
        liquid and envelope seem to compute numbers only: marked @P.cached, each is computed once.

Of a quicker script it says the last alone, where such a function took `WORTH` seconds.

A function's seconds hold what it calls. Library code, the SDK's included, counts for the script's function that
called it. This module uses the standard library alone.
"""

from __future__ import annotations

import _thread
import math
import os
import sys
import threading
import time
from pathlib import Path

SLOW = 5.0  # seconds
WORTH = 0.5  # seconds of one function that computes numbers, which an author would not wait for at every edit
A_CALL = 0.005  # seconds of a mean call: finding a kept result takes about half of that
EVERY = 0.05
_TOOL = 4  # of sys.monitoring's six, one that Python leaves free for any use
_SDK = str(Path(__file__).resolve().parents[1]) + os.sep
_LIBRARY = os.path.dirname(os.__file__) + os.sep
_RUN = _SDK + os.path.join("runner", "__init__.py")


def of_the_author(file: str) -> bool:
    """Whether code of this file is the author's: not Python's own, nor an installed package's or the SDK's."""
    return not (file.startswith(("<", _SDK, _LIBRARY)) or f"{os.sep}site-packages{os.sep}" in file
                or f"{os.sep}dist-packages{os.sep}" in file)


def _at(code) -> str:
    return f"{os.path.basename(code.co_filename)}:{code.co_firstlineno}"


class _Node:
    """A function where it was called from: its seconds with all it calls, those of them in the SDK, and those spent at
    each of its lines."""

    def __init__(self):
        self.seconds, self.sdk, self.calls, self.lines = 0.0, 0.0, {}, {}


class Watch:
    def __init__(self):
        self.root, self.last, self.going = _Node(), time.perf_counter(), True
        self._authors = {}
        self._counted = {}  # code -> [calls, seconds seen], from the first look at it on
        self._all_counted = False
        self._counting, self._looking = None, _thread.allocate_lock()
        self._main = threading.main_thread().ident
        # Not `threading`'s: a script that counts its threads has as many as it made.
        _thread.start_new_thread(self._looks, ())

    def _looks(self) -> None:
        while self.going:
            time.sleep(max(EVERY, self.root.seconds / 1000))
            frame = sys._current_frames().get(self._main) if self.going else None
            if frame is not None:
                with self._looking:
                    if self.going:
                        self.look(frame)
                frame = None  # else what a function held would outlive it until the next look

    def look(self, frame) -> None:
        now = time.perf_counter()
        spent, self.last = now - self.last, now
        path, module, running, sdk = [], None, False, False
        while frame is not None:
            code = frame.f_code
            mine = self._authors.get(code.co_filename)
            if mine is None:
                mine = self._authors[code.co_filename] = of_the_author(code.co_filename)
            if mine:
                name = code.co_name
                if name == "<module>":
                    module = module or (code, frame.f_lineno, sdk)
                elif not name.startswith("<") or name == "<lambda>":  # a comprehension is its function's
                    path.append((code, frame.f_lineno, sdk))
            elif code.co_name == "run" and code.co_filename == _RUN:
                running = True  # what called it is the script's last line
                break
            elif code.co_filename.startswith(_SDK) and code.co_filename != __file__:
                sdk = True
            frame = frame.f_back
        self.root.seconds += spent
        node, seen = self.root, set()
        for code, line, inner in reversed(path or [module or (None, 0, True)]):
            if code in seen:  # a recursion is its first call
                continue
            seen.add(code)
            self._count(code, spent)
            node = node.calls.setdefault((code, running and code is None), _Node())
            node.seconds += spent
            node.sdk += spent if inner else 0.0
            at = line
        node.lines[at] = node.lines.get(at, 0.0) + spent

    def _count(self, code, spent: float) -> None:
        """Has Python count a function's calls from the first look at it on."""
        if code is None or code.co_name == "<module>":
            return
        if (counted := self._counted.get(code)) is not None:
            counted[1] += spent
            return
        self._counted[code] = [1, spent]
        monitoring = getattr(sys, "monitoring", None)  # from Python 3.12 on
        try:  # where another tool has our place, or takes it, nothing is counted
            if self._counting is None:
                self._counting = False
                if monitoring is not None:
                    monitoring.use_tool_id(_TOOL, __name__)
                    self._counting = self._all_counted = True
                    monitoring.register_callback(_TOOL, monitoring.events.PY_START, self._called)
            if self._counting:
                monitoring.set_local_events(_TOOL, code, monitoring.events.PY_START)
        except ValueError:
            self._counting = self._all_counted = False

    def _called(self, code, _) -> None:
        """A call of `code` begins. Told of the first few hundred alone where they are far too short, since this takes
        longer than many a small function."""
        counted = self._counted[code]
        counted[0] += 1
        if counted[0] % 200 == 0 and counted[1] + 2 * EVERY < A_CALL / 2 * counted[0]:
            counted[0] = math.inf
            sys.monitoring.set_local_events(_TOOL, code, 0)

    def stop(self) -> None:
        """Stops looking and counting."""
        # The thread may be within a look; in a copy of the process, made while it was, it never ends that one.
        held = self._looking.acquire(timeout=0.5)
        self.going = False
        if self._counting:
            self._counting = False
            try:
                for code in self._counted:
                    sys.monitoring.set_local_events(_TOOL, code, 0)
                sys.monitoring.register_callback(_TOOL, sys.monitoring.events.PY_START, None)
                sys.monitoring.free_tool_id(_TOOL)
            except ValueError:  # somebody else freed it
                self._all_counted = False
        if held:
            self._looking.release()

    def end(self) -> list[dict]:
        """Stops looking. The functions that took the time, each followed by those it called: a row for each."""
        self.stop()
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
                        row["at"] = _at(code)
                    line, seconds = max(n.lines.items(), key=lambda kv: kv[1], default=(0, 0.0))
                    if seconds >= max(least, sum(n.lines.values()) / 2):
                        row["line"], row["line_seconds"] = line, round(seconds, 2)
                rows.append(row)
                if depth < 2:
                    tell(n, depth + 1)

        tell(self.root, 0)
        return rows

    def numbers(self) -> list[dict]:
        """The functions that took `WORTH` seconds and ran next to nothing of the SDK, by what they took: of those that
        call each other the outermost, and none whose calls are too short to look a result up for, or weren't counted."""
        if not self._all_counted:
            return []
        found: dict = {}

        def search(node: _Node) -> None:
            for (code, _), n in node.calls.items():
                if code is None or code.co_name in ("<module>", "<lambda>") or n.sdk > 0.02 * n.seconds:
                    search(n)
                else:
                    found[code] = found.get(code, 0.0) + n.seconds

        search(self.root)
        return [{"seconds": round(s, 2), "function": c.co_qualname.replace("<locals>.", ""), "at": _at(c)}
                for c, s in sorted(found.items(), key=lambda kv: -kv[1])
                if s >= WORTH and self._counted[c][1] >= A_CALL * self._counted[c][0]]


_watch: Watch | None = None


def begin() -> None:
    """Begins to look, or begins again: what was seen so far is forgotten."""
    global _watch
    if _watch is not None:
        _watch.stop()
    _watch = Watch()


def end(marked=()) -> dict:
    """Stops looking, and says where the time went if it was long, and which functions of the author's would be worth
    an `@P.cached`: the report's `builder.where` and `builder.numbers`. `marked`: where those that have one are."""
    global _watch
    watch, _watch = _watch, None
    if watch is None:
        return {}
    rows, numbers = watch.end(), [r for r in watch.numbers() if r["at"] not in marked][:4]
    if not rows and not numbers:
        return {}
    lines = []
    if rows:
        lines = [f"palladion: the script took {watch.root.seconds:.1f} s before the build:", *map(_line, rows)]
    if numbers:
        names = [r["function"] if rows else f"{r['function']} ({r['at']}, {r['seconds']:.1f} s)" for r in numbers]
        several = len(names) > 1
        lines.append(f"{'    ' if rows else 'palladion: '}{', '.join(names[:-1])}{' and ' if several else ''}{names[-1]} "
                     f"seem{'' if several else 's'} to compute numbers only: marked @P.cached, {'each' if several else 'it'} "
                     "is computed once.")
    print("\n".join(lines), file=sys.stderr, flush=True)
    return ({"where": rows} if rows else {}) | ({"numbers": numbers} if numbers else {})


def _line(row: dict) -> str:
    text = f"{row['seconds']:8.1f} s  {'  ' * row['depth']}{row['function']}"
    if "at" in row:
        text += f" ({row['at']})"
    if "line" in row:
        text += f", {row['line_seconds']:.1f} at line {row['line']}"
    return text
