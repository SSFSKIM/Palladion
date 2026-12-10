"""The `.pldn` container (C1 FD4), as cpp/ir/include/palladion/ir/container.h lays it out.

Python writes only the wire form: the IR buffer and the resources, with every hash
left zero, since Python computes no hash (FD3); `pld-ir` builds the package.
Reading is here for tests and tools that inspect a built package.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass

MAGIC = b"PLDN"
VERSION = 1
FLAG_BUILT = 1
HEADER_SIZE = 128
ENTRY_SIZE = 48
ALIGNMENT = 64


def _align(n: int) -> int:
    return (n + ALIGNMENT - 1) // ALIGNMENT * ALIGNMENT


def write_wire(ir: bytes, resources: list[bytes]) -> bytes:
    """A wire container: `ir` (a finished ScenePackage buffer) and its resources,
    entry i being ScenePackage.resources[i]."""
    table_offset = HEADER_SIZE
    ir_offset = _align(table_offset + len(resources) * ENTRY_SIZE)
    end = ir_offset + len(ir)
    offsets = []
    for r in resources:
        offsets.append(_align(end))
        end = offsets[-1] + len(r)
    out = bytearray(end)
    struct.pack_into("<4sIIIQQQQ", out, 0, MAGIC, VERSION, 0, len(resources), ir_offset, len(ir), table_offset, end)
    for i, (r, off) in enumerate(zip(resources, offsets)):
        struct.pack_into("<QQ", out, table_offset + i * ENTRY_SIZE + 32, off, len(r))
        out[off:off + len(r)] = r
    out[ir_offset:ir_offset + len(ir)] = ir
    return bytes(out)


@dataclass(frozen=True)
class Container:
    flags: int
    ir: bytes
    resources: list[tuple[bytes, bytes]]  # (hash, bytes)
    package_hash: bytes

    @property
    def built(self) -> bool:
        return bool(self.flags & FLAG_BUILT)


def _parse(data, resources: list | None = None) -> tuple[int, int, int]:
    """The container's one parser: its header and table checked for version, size, alignment
    and bounds, as `(flags, ir_offset, ir_size)`. Each resource is checked; only when
    `resources` is given is it copied into it, as `(hash, bytes)`."""
    if len(data) < HEADER_SIZE or data[:4] != MAGIC:
        raise ValueError("not a .pldn container")
    _, version, flags, count, ir_offset, ir_size, table_offset, size = struct.unpack_from("<4sIIIQQQQ", data, 0)
    if version != VERSION or size != len(data):
        raise ValueError("unsupported container version or wrong size")

    def check(what: str, off: int, n: int, aligned: bool = True) -> None:
        if aligned and off % ALIGNMENT:
            raise ValueError(f"{what} is misaligned")
        if off > size or n > size - off:
            raise ValueError(f"{what} is out of bounds")

    check("IR", ir_offset, ir_size)
    check("resource table", table_offset, count * ENTRY_SIZE, aligned=False)
    keep = resources is not None
    for i in range(count):
        e = table_offset + i * ENTRY_SIZE
        off, n = struct.unpack_from("<QQ", data, e + 32)
        check(f"resource {i}", off, n)
        if keep:
            resources.append((bytes(data[e:e + 32]), bytes(data[off:off + n])))
    return flags, ir_offset, ir_size


def ir_span(data) -> tuple[int, int]:
    """Where the IR lies in a container, `(offset, size)`, checked as `read` checks it, for a
    reader that takes the FlatBuffer in place (bytes or a memoryview; nothing is copied)."""
    _, ir_offset, ir_size = _parse(data)
    return ir_offset, ir_size


def read(data: bytes) -> Container:
    """Parses a container, checking alignment and bounds; `pld-ir verify` checks a
    built package fully (FlatBuffers verification, hashes)."""
    resources: list[tuple[bytes, bytes]] = []
    flags, ir_offset, ir_size = _parse(data, resources)
    return Container(flags, bytes(data[ir_offset:ir_offset + ir_size]), resources, bytes(data[48:80]))
