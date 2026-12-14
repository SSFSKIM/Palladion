"""The one handle call in progress. The SDK consults it only at its state primitives.

Outside an updater no read or edit is changed, including the ordinary authoring
semantics of a bound method after the loop. A step never swaps a class or an object.
"""

from contextvars import ContextVar

step = ContextVar("baked_step", default=None)
