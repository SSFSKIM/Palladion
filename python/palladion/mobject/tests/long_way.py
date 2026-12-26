"""The SDK with every quick way off, so that what the long ways answer can be held against it.

The quick ways answer for what is plain (numbers alone, no owner, no class's own way), and stand aside for the rest
(`test_quick_ways.py`). When something new decides what a read or an edit goes by, they still answer where it is not
asked. `with long_way():` builds the long way alone; as a plugin this file runs any tests both ways and writes a line for
each package a test makes, so two runs of the whole suite are compared as text:

    PACKAGES=/tmp/quick              pytest -p palladion.mobject.tests.long_way python/palladion
    PACKAGES=/tmp/long LONG_WAY=1    pytest -p palladion.mobject.tests.long_way python/palladion
    diff <(sort /tmp/quick/*) <(sort /tmp/long/*)

`SEEDS=20` runs the films drawn by chance with 20 times their seeds, either way.
"""

from __future__ import annotations

import contextlib
import hashlib
import os
from pathlib import Path

import pytest

from palladion.core.scene import Scene
from palladion.mobject import membership, plain_reads, style, typeset, vmobject


def _alone(self):
    self.outer = membership.reading.trees
    membership.reading.trees = None


def _alone_looking(self):
    _alone(self)
    self.held = membership.reading.groups
    membership.reading.groups = None


def turn_off(patch) -> None:
    patch.setattr(vmobject, "_own_way", lambda cls, names: True)  # a plain path's points, its ends, its making, its edits
    patch.setattr(vmobject, "_unbroken", lambda P: False)
    patch.setattr(style, "_own_setters", lambda cls: True)
    patch.setattr(membership.steady, "__enter__", _alone)  # what one read works out once for all it holds
    patch.setattr(membership.looking, "__enter__", _alone_looking)
    patch.setattr(typeset, "asks_still", lambda node, kind, request: typeset.node_request(node, kind) == request)
    whole = plain_reads._box_component
    patch.setattr(plain_reads, "_box_component", lambda h, channel, component, groups=None: whole(h, channel, component))


@contextlib.contextmanager
def long_way():
    with pytest.MonkeyPatch.context() as patch:
        turn_off(patch)
        yield


_test, _count = [""], [0]


def pytest_configure(config) -> None:
    if os.environ.get("LONG_WAY"):
        turn_off(pytest.MonkeyPatch())
    if not (folder := os.environ.get("PACKAGES")):
        return
    Path(folder).mkdir(parents=True, exist_ok=True)
    out, to_wire = Path(folder, str(os.getpid())).open("a"), Scene.to_wire

    def noted(self, *args, **kwargs):
        wire = to_wire(self, *args, **kwargs)
        if isinstance(wire, (bytes, bytearray)):
            _count[0] += 1
            print(_test[0], _count[0], hashlib.sha256(wire).hexdigest()[:20], file=out, flush=True)
        return wire

    Scene.to_wire = noted


@pytest.hookimpl(tryfirst=True)
def pytest_generate_tests(metafunc) -> None:
    marks, times = metafunc.definition.own_markers, int(os.environ.get("SEEDS", 1))
    for i, mark in enumerate(marks):
        if mark.name == "parametrize" and mark.args[0] in ("seed", "block") and type(some := mark.args[1]) is range:
            more = range(some.start, some.start + times * len(some))
            marks[i] = pytest.mark.parametrize(mark.args[0], more, *mark.args[2:], **mark.kwargs).mark


@pytest.hookimpl(tryfirst=True)
def pytest_runtest_setup(item) -> None:
    _test[0], _count[0] = item.nodeid.replace(" ", "_"), 0
