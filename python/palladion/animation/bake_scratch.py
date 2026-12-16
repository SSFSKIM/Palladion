"""Detached geometry used to compute a step, never added to the scene.

A primitive's constructor initializes its own fresh node. Those initial writes
are not journals of edits to the scene. Once it returns, reads and edits run
through exactly the same call context as every other handle. The loop owns
the private nodes so their ids cannot be reused during a later call.
"""

from __future__ import annotations

from contextlib import contextmanager

import numpy as np

from palladion.core.nodes import _STEPPING
from palladion.geometry.arc import Circle, Dot
from palladion.geometry.line import Line
from palladion.geometry.polygram import Rectangle, Square
from palladion.mobject.stepping import CALL, register

_IN_CALL = False
register(globals())


def _data(x):
    if type(x) in (float, int, bool, str, type(None), np.float64, np.int64):
        return True
    if type(x) in (tuple, list):
        return all(_data(v) for v in x)
    return type(x) is np.ndarray and x.dtype.kind in "fiu"


@contextmanager
def constructors(call):
    source = call.reads.source.source
    scratch = getattr(source, "scratch", None)
    if scratch is None or source.phase == "do":
        yield
        return

    def constructor(cls, init):
        def make(self, *args, **kwargs):
            if not _IN_CALL or CALL.get() is not call or type(self) is not cls or "node" in vars(self) or \
                    not all(_data(x) for x in (*args, *kwargs.values())):
                return init(self, *args, **kwargs)
            # Only the built-in primitive's own initializer with data arguments
            # runs here: no handle, subclass hook, expression or callback.
            token, node_token = CALL.set(None), _STEPPING.set(None)
            call.initializing = self
            try:
                init(self, *args, **kwargs)
            finally:
                call.initializing = None
                _STEPPING.reset(node_token)
                CALL.reset(token)
            scratch[id(self.node)] = self.node

        return make

    saved = {c: c.__init__ for c in (Circle, Dot, Line, Rectangle, Square)}
    try:
        for c, init in saved.items():
            c.__init__ = constructor(c, init)
        yield
    finally:
        for c, init in saved.items():
            c.__init__ = init
