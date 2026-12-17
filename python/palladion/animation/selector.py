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


def capture(leaf: int, producer: Producer | None = None, starts: Iterable[Producer] = ()) -> Binding:
    return leaf, pack("<BII", 1, *(producer if producer is not None else (_WORLD, _WORLD))) + _starts(starts)


def sample(leaf: int, producer: Producer, j: int) -> Binding:
    return leaf, pack("<BIIQ", 2, *producer, j)


def end(leaf: int, producer: Producer) -> Binding:
    return leaf, pack("<BII", 3, *producer)


def selector(starts: Iterable[Producer] = (), bindings: Iterable[Binding] = ()) -> bytes:
    ordered = sorted(bindings)
    if len({leaf for leaf, _ in ordered}) != len(ordered):
        raise ValueError("duplicate leaf")
    return (b"\1" + _starts(starts) + pack("<I", len(ordered))
            + b"".join(pack("<I", leaf) + version for leaf, version in ordered))
