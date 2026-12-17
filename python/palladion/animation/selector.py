"""Canonical build-query records; see eval/build_query.h. No package fields.

A leaf is 0 (the root), or one plus its Composition.reads index. Producers
are (track, clip) in the package being queried, not authoring identities.
"""
from collections.abc import Iterable
from struct import pack

Producer = tuple[int, int]
Binding = tuple[int, bytes]
_WORLD = 0xffffffff


def read_record(node: int, channel: int = 0, property: int = 0, component: int = 0,
                frame: int = _WORLD) -> bytes:
    return pack("<IBHII", node, channel, property, component, frame)


def _starts(starts: Iterable[Producer]) -> bytes:
    ordered = sorted(starts)
    if len(set(ordered)) != len(ordered):
        raise ValueError("duplicate start")
    return pack("<I", len(ordered)) + b"".join(pack("<II", *p) for p in ordered)


def base(leaf: int) -> Binding:
    return leaf, b"\0"


def capture(leaf: int, producer: Producer | None = None, starts: Iterable[Producer] = (), *,
            frame: int | None = None, bindings: Iterable[Binding] = ()) -> Binding:
    """Without a frame, capture now. With one, keep the recorded producing cut.

    Nested bindings are the expression's own inputs (no leaf 0). When
    frame is the consumer frame and there are no inputs, omit frame.
    """
    pair = producer if producer is not None else (_WORLD, _WORLD)
    inputs = tuple(bindings)
    if frame is None:
        if inputs:
            raise ValueError("recorded inputs require a producing frame")
        return leaf, pack("<BII", 1, *pair) + _starts(starts)
    if any(i == 0 for i, _ in inputs):
        raise ValueError("the recorded root already has a binding")
    return leaf, pack("<BIIQ", 4, *pair, frame) + _cut(starts, inputs)


def sample(leaf: int, producer: Producer, j: int) -> Binding:
    return leaf, pack("<BIIQ", 2, *producer, j)


def end(leaf: int, producer: Producer) -> Binding:
    return leaf, pack("<BII", 3, *producer)


def _cut(starts: Iterable[Producer], bindings: Iterable[Binding]) -> bytes:
    ordered = sorted(bindings)
    if len({leaf for leaf, _ in ordered}) != len(ordered):
        raise ValueError("duplicate leaf")
    return (_starts(starts) + pack("<I", len(ordered))
            + b"".join(pack("<I", leaf) + version for leaf, version in ordered))


def selector(starts: Iterable[Producer] = (), bindings: Iterable[Binding] = ()) -> bytes:
    return b"\1" + _cut(starts, bindings)
