"""Whether a read made among one instant's writes reads one value wherever it stands among them.

At one instant Manim makes several writes in turn, and a call made there reads the state the
writes before it leave. Manim CE 0.20.1's order at a frame where a play ends: each animation's
`finish()` and then its `clean_up_from_scene`, in the play's order, then the after-loop
`update_mobjects(0)` (scene/scene.py:1376-1380); then the script's body, in its order; then the
next play's `add_mobjects_from_animations` and `begin_animations` (1308, 1327-1331). Where a call
stands among them is not always proved, so a read there is given only where it is invariant
(`check`): the keys it depends on hold one value jointly at every prefix of the writes, in every
order Manim may make them in, the state before them all (the frame before's) and the state after
them (the frame's) included. That value is then what the call reads wherever it stands.

Shared by the Python stepped bake (`bake.py`) and the Manim-clock emitter, so the two judge an
instant alike.
"""

from __future__ import annotations

import itertools
from collections.abc import Callable, Hashable, Iterable, Mapping, Sequence
from dataclasses import dataclass

MAX_WRITES = 6  # the writes to a read's keys `check` enumerates at one instant; more are refused by name


@dataclass(frozen=True)
class Write:
    """One write Manim makes at the instant: `keys`, every key it may change; `apply`, given the
    state before it (key -> value, the read's keys only), the value it leaves in each key it
    changes (a key it does not name keeps its value), or None where what it writes is not known;
    `label`, what it is, for a refusal."""

    keys: frozenset
    apply: Callable[[Mapping], Mapping] | None
    label: str = ""


@dataclass(frozen=True)
class Group:
    """Writes Manim makes together, one group after another: in `writes`' order where `ordered`,
    else in any order (the orders `check` takes are every one of these)."""

    writes: tuple
    ordered: bool = True


@dataclass(frozen=True)
class Served:
    """The read is invariant: `value`, `evaluate` of the one state its keys hold."""

    value: object


@dataclass(frozen=True)
class Refused:
    """The read is not given: `reason` is "differs" (`key` holds `first` before the writes and
    `then` after `write`, or after them all where `write` is None), "unknown" (`write` changes
    `key`, a key the read depends on, to a value not known) or "too-many" (`count` writes, more
    than `MAX_WRITES`, change its keys)."""

    reason: str
    key: Hashable = None
    first: object = None
    then: object = None
    write: Write | None = None
    count: int = 0


def check(groups: Sequence[Group], deps: Iterable[Hashable], before: Mapping, after: Mapping,
          evaluate: Callable[[Mapping], object]) -> Served | Refused:
    """Whether a read of keys `deps` is invariant across the writes of `groups` (the module's
    docstring); `before` and `after` hold each key's value before the writes and after them.

    The fast path: where no write may change a key of `deps`, the read is invariant where each
    key holds one value before and after (a key nothing writes there, the scene's time, may still
    differ between the two frames). Else each order Manim may make the writes that may change
    those keys in is played from `before`, and every prefix, and `after`, is compared with it."""
    deps = tuple(dict.fromkeys(deps))
    want = {k: before[k] for k in deps}
    relevant = [(ws, g.ordered) for g in groups
                if (ws := tuple(w for w in g.writes if not w.keys.isdisjoint(deps)))]
    count = sum(len(ws) for ws, _ in relevant)
    if count > MAX_WRITES:
        return Refused("too-many", count=count)
    for ws, _ in relevant:
        for w in ws:
            if w.apply is None:
                return Refused("unknown", key=next(k for k in deps if k in w.keys), write=w)
    orders = [[ws] if ordered else list(itertools.permutations(ws)) for ws, ordered in relevant]
    for picked in itertools.product(*orders):
        state = dict(want)
        for w in itertools.chain.from_iterable(picked):
            for k, v in w.apply(dict(state)).items():
                if k not in state:
                    continue
                if not _same(v, want[k]):
                    return Refused("differs", key=k, first=want[k], then=v, write=w)
                state[k] = v
    for k in deps:
        if not _same(after[k], want[k]):
            return Refused("differs", key=k, first=want[k], then=after[k])
    return Served(evaluate(want))


def _same(a, b) -> bool:
    """Equal as values are compared: exactly, a tuple component by component."""
    if isinstance(a, tuple) and isinstance(b, tuple):
        return len(a) == len(b) and all(_same(x, y) for x, y in zip(a, b))
    try:
        return bool(a == b)
    except (TypeError, ValueError):
        return a is b
