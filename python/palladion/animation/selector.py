"""Canonical build-query records; see eval/build_query.h. No package fields.

The track and clip numbers are indices in the compile being served. A
Recorded binding scopes its inputs (including captures) to its own cut.

Provisional (main's ruling, 2026-12-17): these records and the "selected"
state stand until C3's boundary-execution M3 design binds them; M3, their
only consumer, is being redesigned.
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


def base(track: int) -> Binding:
    return track, b"\0"


def capture(track: int, clip: int | None = None, starts: Iterable[Producer] = (), *,
            frame: int | None = None, bindings: Iterable[Binding] = ()) -> Binding:
    """Capture at the consumer, or keep a Recorded cut with its input versions.

    The producer is clip on this track (None for no absolute clip).
    At the consumer frame without nested bindings, omit frame.
    """
    index = _WORLD if clip is None else clip
    inputs = tuple(bindings)
    if frame is None:
        if inputs:
            raise ValueError("recorded inputs require a producing frame")
        return track, pack("<BI", 1, index) + _starts(starts)
    return track, pack("<BIQ", 4, index, frame) + _cut(starts, inputs)


def sample(track: int, clip: int, j: int) -> Binding:
    return track, pack("<BIQ", 2, clip, j)


def end(track: int, clip: int) -> Binding:
    return track, pack("<BI", 3, clip)


def _cut(starts: Iterable[Producer], bindings: Iterable[Binding]) -> bytes:
    ordered = sorted(bindings)
    if len({track for track, _ in ordered}) != len(ordered):
        raise ValueError("duplicate track")
    return (_starts(starts) + pack("<I", len(ordered))
            + b"".join(pack("<I", track) + version for track, version in ordered))


def selector(starts: Iterable[Producer] = (), bindings: Iterable[Binding] = ()) -> bytes:
    return b"\2" + _cut(starts, bindings)
