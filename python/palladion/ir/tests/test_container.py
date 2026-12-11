"""Where the IR lies in a `.pldn` container, found without copying anything: the same
header checks as `container.read`, so a container `read` refuses is refused alike."""

from __future__ import annotations

import struct

import pytest

from palladion.ir import container

IR = bytes(range(40))


def _wire() -> bytes:
    return container.write_wire(IR, [b"one resource", b"another"])


def _with(wire: bytes, fmt: str, offset: int, *values) -> bytes:
    out = bytearray(wire)
    struct.pack_into(fmt, out, offset, *values)
    return bytes(out)


def test_the_irs_span_is_where_read_finds_it_and_nothing_is_copied() -> None:
    wire = _wire()
    offset, size = container.ir_span(memoryview(wire))
    assert wire[offset:offset + size] == container.read(wire).ir == IR


BAD = {
    "truncated below the header": lambda w: w[:container.HEADER_SIZE - 1],
    "truncated after it": lambda w: w[:-1],
    "a wrong magic": lambda w: b"PLDX" + w[4:],
    "a wrong version": lambda w: _with(w, "<I", 4, container.VERSION + 1),
    "an IR out of bounds": lambda w: _with(w, "<Q", 24, len(w)),
    "a misaligned IR": lambda w: _with(w, "<Q", 16, struct.unpack_from("<Q", w, 16)[0] + 1),
    "a resource out of bounds": lambda w: _with(w, "<Q", container.HEADER_SIZE + 40, len(w)),
    "a view of chars, not bytes": lambda w: memoryview(w).cast("c"),
}


@pytest.mark.parametrize("name", list(BAD))
def test_a_container_read_refuses_is_refused_alike(name) -> None:
    bad = BAD[name](_wire() if name != "a view of chars, not bytes" else container.write_wire(b"", []))
    with pytest.raises(ValueError) as by_read:
        container.read(bad)
    with pytest.raises(ValueError) as by_span:
        container.ir_span(bad)
    assert str(by_span.value) == str(by_read.value), name


def test_the_span_keeps_nothing_per_resource() -> None:
    """`ir_span` checks every resource entry and keeps none of them: its peak allocation does
    not grow with the resource count."""
    import tracemalloc

    wire = container.write_wire(IR, [b"x"] * 20_000)
    tracing = tracemalloc.is_tracing()  # on already under PYTHONTRACEMALLOC: measured, and left on
    if tracing:
        before = tracemalloc.get_traced_memory()[0]
        tracemalloc.reset_peak()
    else:
        tracemalloc.start()
        before = 0
    try:
        container.ir_span(wire)
        peak = tracemalloc.get_traced_memory()[1] - before
    finally:
        if not tracing:
            tracemalloc.stop()
    assert peak < 64 * 1024, peak
