"""The admit switch, a measurement switch only (no SDK file changes): at a class's raise
sites the guard takes the path it protects, by a line jump past the guard's block (or into its
else branch), a jump to the enclosing loop's header, or a return of None from a function the
raise ends. Every bypass is recorded in `Switch.log`.

`Switch(sites)`: sites are (file under python/, line). Use as a context manager."""
from __future__ import annotations

import functools
import importlib
import os
import sys
import threading
from pathlib import Path

import common

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import shape  # noqa: E402

_SHAPES = None


def shapes():
    global _SHAPES
    if _SHAPES is None:
        _SHAPES = shape.sites(common.ROOT)
    return _SHAPES


def _loop_header(rel, line):
    """The header line of the innermost for/while holding `line` (for a raise that ends a loop body)."""
    import ast
    tree = ast.parse((common.ROOT / "python" / rel).read_text())
    best = None
    for n in ast.walk(tree):
        if isinstance(n, (ast.For, ast.While)) and n.lineno < line <= (n.end_lineno or 0):
            if best is None or n.lineno > best.lineno:
                best = n
    return best.lineno if best else None


class Switch:
    def __init__(self, sites, qualnames=None):
        self.jumps, self.returns, self.unswitchable = {}, {}, []
        self.log: list = []
        qualnames = qualnames or {}
        for rel, line in sites:
            sh = shapes().get((rel, line))
            q = qualnames.get(f"{rel}:{line}") or qualnames.get((rel, line))
            absf = str(common.ROOT / "python" / rel)
            if sh is None:
                self.unswitchable.append((rel, line, "not a raise site"))
            elif sh["jump"] is not None:
                self.jumps[(absf, line)] = sh["jump"]
            elif sh["via"] in ("For", "While", "function") and not sh["returns_value"] and q:
                # a raise that ends a loop body or the function: the guard returns None (a jump to a loop
                # header would re-evaluate the iterable and run the loop again)
                self.returns[(rel, line)] = q
            else:
                self.unswitchable.append((rel, line, f"no statement to take after the raise ({sh['via']})"))
        self.files = {f for f, _ in self.jumps}
        self.lines = {}
        for (f, l), t in self.jumps.items():
            self.lines.setdefault(f, {})[l] = t
        self._wrapped = []
        self.count = 0

    # -- line jumps
    def _global(self, frame, event, arg):
        if event == "call" and frame.f_code.co_filename in self.files:
            mine = self.lines[frame.f_code.co_filename]
            lo = frame.f_code.co_firstlineno
            if any(l >= lo for l in mine):
                return self._local
        return None

    def _local(self, frame, event, arg):
        if event == "line":
            t = self.lines.get(frame.f_code.co_filename, {}).get(frame.f_lineno)
            if t is not None:
                rec = {"site": (os.path.relpath(frame.f_code.co_filename, common.ROOT / "python"), frame.f_lineno),
                       "to": t, "how": "jump"}
                try:
                    frame.f_lineno = t
                except ValueError as e:
                    rec["how"], rec["error"] = "jump refused by Python", str(e)
                self.log.append(rec)
                self.count += 1
                if self.count > 100000:
                    raise RuntimeError("harness: the admit switch ran away (over 100000 bypasses)")
        return self._local

    # -- returns
    def _wrap(self, rel, line, qualname):
        mod = importlib.import_module(rel[:-3].replace("/", ".").removesuffix(".__init__"))
        parts = qualname.split(".")
        if "<locals>" in parts:
            self.unswitchable.append((rel, line, "a nested function: no attribute to wrap"))
            return
        owner = mod
        for p in parts[:-1]:
            owner = getattr(owner, p)
        orig = owner.__dict__[parts[-1]] if isinstance(owner, type) else getattr(owner, parts[-1])
        fn = orig.__func__ if isinstance(orig, (staticmethod, classmethod)) else orig
        absf = str(common.ROOT / "python" / rel)
        log = self.log

        @functools.wraps(fn)
        def wrapper(*a, **k):
            try:
                return fn(*a, **k)
            except Exception as e:
                tb, last = e.__traceback__, None
                while tb is not None:
                    last = tb
                    tb = tb.tb_next
                if last is not None and last.tb_frame.f_code.co_filename == absf and \
                        common.raise_lines().get((rel, last.tb_lineno)) == (rel, line):
                    log.append({"site": (rel, line), "how": "return None"})
                    return None
                raise
        patched = type(orig)(wrapper) if isinstance(orig, (staticmethod, classmethod)) else wrapper
        setattr(owner, parts[-1], patched)
        self._wrapped.append((owner, parts[-1], orig))

    def __enter__(self):
        for (rel, line), q in self.returns.items():
            self._wrap(rel, line, q)
        if self.jumps:
            sys.settrace(self._global)
            threading.settrace(self._global)
        return self

    def __exit__(self, *exc):
        sys.settrace(None)
        threading.settrace(None)
        for owner, name, orig in reversed(self._wrapped):
            setattr(owner, name, orig)
        self._wrapped.clear()
        return False
