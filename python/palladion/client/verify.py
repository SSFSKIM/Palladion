"""Structural verification of FlatBuffers from palladiond, before anything reads them
(C1 FD14: the receiver verifies every message; owner K3).

Python's FlatBuffers runtime has no verifier, and its generated getters follow offsets
unchecked. `verify` does what the C++ `flatbuffers::Verifier` does, driven by the schema
itself (`cpp/daemon/ipc/schema/*.fbs`, read once): every table, vtable, field, string
(with its terminator), vector and union member must lie inside the buffer, aligned, and
every offset must point forward. A buffer that passes can be read with the generated
getters without reading out of bounds.
"""

from __future__ import annotations

import re
import struct
from dataclasses import dataclass
from functools import cache
from pathlib import Path

SCALARS = {
    "bool": 1, "byte": 1, "ubyte": 1, "int8": 1, "uint8": 1,
    "short": 2, "ushort": 2, "int16": 2, "uint16": 2,
    "int": 4, "uint": 4, "float": 4, "int32": 4, "uint32": 4, "float32": 4,
    "long": 8, "ulong": 8, "double": 8, "int64": 8, "uint64": 8, "float64": 8,
}
MAX_DEPTH = 64


class VerifyError(Exception):
    pass


@dataclass(frozen=True)
class Schema:
    tables: dict[str, list[tuple[str, str]]]   # name -> [(field, type)] in slot order (a union is one entry)
    structs: dict[str, tuple[int, int]]        # name -> (size, alignment)
    enums: dict[str, str]                      # name -> underlying scalar
    unions: dict[str, list[str]]               # name -> member tables, type 1 first


BLOCK = re.compile(r"\s*(table|struct|enum|union)\s+(\w+)\s*(?::\s*(\w+))?\s*\{([^{}]*)\}")
STATEMENT = re.compile(r"\s*(?:include\s+\"[^\"]*\"|namespace\s+[\w.]+|root_type\s+\w+|file_identifier\s+\"\w{4}\")\s*;")
FIELD = re.compile(r"\s*(\w+)\s*:\s*(\[\w+(?::\d+)?\]|\w+)\s*(?:=\s*[\w.+-]+\s*)?;")
ARRAY = re.compile(r"\[(\w+):(\d+)\]")  # a struct's fixed-length array
ENUM_VALUE = re.compile(r"\s*\w+\s*(?:=\s*\d+\s*)?(?:,|$)")


def _whole(pattern: re.Pattern, text: str, what: str) -> list[re.Match]:
    """Every match of `pattern` covering `text` end to end; anything else (an attribute,
    a construct this parser does not know) raises, so verification never silently skips."""
    out, at = [], 0
    while text[at:].strip():
        m = pattern.match(text, at)
        if not m or m.end() == at:
            raise VerifyError(f"unsupported schema syntax in {what}: {text[at:at + 60].strip()!r}")
        out.append(m)
        at = m.end()
    return out


def parse_schema(*texts: str) -> Schema:
    """The subset of the FlatBuffers schema language palladiond's schemas use; any other
    syntax raises VerifyError."""
    tables: dict[str, list[tuple[str, str]]] = {}
    struct_fields: dict[str, list[str]] = {}
    enums: dict[str, str] = {}
    unions: dict[str, list[str]] = {}
    for text in texts:
        text = re.sub(r"//[^\n]*", "", text)
        at = 0
        while text[at:].strip():
            m = STATEMENT.match(text, at)
            if m:
                at = m.end()
                continue
            m = BLOCK.match(text, at)
            if not m:
                raise VerifyError(f"unsupported schema syntax: {text[at:at + 60].strip()!r}")
            at = m.end()
            kind, name, base, body = m.groups()
            if (kind == "enum") != (base is not None):
                raise VerifyError(f"unsupported schema syntax in {kind} {name}")
            if kind == "enum":
                if base not in SCALARS or base in ("bool", "float", "double", "float32", "float64"):
                    raise VerifyError(f"enum {name} has the unsupported type {base}")
                _whole(ENUM_VALUE, body, f"enum {name}")
                enums[name] = base
            elif kind == "union":
                _whole(ENUM_VALUE, body, f"union {name}")
                unions[name] = [v.strip() for v in body.split(",") if v.strip()]
            else:
                fields = [(f.group(1), f.group(2)) for f in _whole(FIELD, body, f"{kind} {name}")]
                if kind == "table":
                    tables[name] = fields
                else:
                    struct_fields[name] = [t for _f, t in fields]
    known = set(SCALARS) | set(enums) | set(unions) | set(tables) | set(struct_fields) | {"string"}
    for name, fields in tables.items():
        for field, ftype in fields:
            if ARRAY.fullmatch(ftype):
                raise VerifyError(f"{name}.{field} has the unsupported type {ftype}")
            inner = ftype[1:-1] if ftype.startswith("[") else ftype
            if inner not in known or (ftype.startswith("[") and inner in unions):
                raise VerifyError(f"{name}.{field} has the unsupported type {ftype}")
    for name, types in struct_fields.items():
        for t in types:
            array = ARRAY.fullmatch(t)
            if array:
                t = array.group(1)
                if t not in SCALARS and t not in enums or int(array.group(2)) == 0:
                    raise VerifyError(f"struct {name} has the unsupported field type {array.group(0)}")
                continue
            if t.startswith("["):
                raise VerifyError(f"struct {name} has the unsupported field type {t}")
            if t not in SCALARS and t not in enums and t not in struct_fields:
                raise VerifyError(f"struct {name} has the unsupported field type {t}")

    structs: dict[str, tuple[int, int]] = {}

    def struct_layout(name: str) -> tuple[int, int]:
        if name not in structs:
            size, align = 0, 1
            for t in struct_fields[name]:
                array = ARRAY.fullmatch(t)
                if array:
                    a = SCALARS[enums.get(array.group(1), array.group(1))]
                    s = a * int(array.group(2))
                else:
                    s, a = (SCALARS[enums.get(t, t)],) * 2 if enums.get(t, t) in SCALARS else struct_layout(t)
                size = (size + a - 1) // a * a + s
                align = max(align, a)
            structs[name] = ((size + align - 1) // align * align, align)
        return structs[name]

    for name in struct_fields:
        struct_layout(name)
    return Schema(tables, structs, enums, unions)


class _Verifier:
    def __init__(self, buf: bytes, schema: Schema):
        self.buf, self.n, self.s = buf, len(buf), schema
        self.end = 0  # the furthest byte any verified object reaches

    def check(self, ok: bool, what: str) -> None:
        if not ok:
            raise VerifyError(what)

    def span(self, at: int, size: int, align: int, what: str) -> None:
        self.check(at >= 0 and size >= 0 and at + size <= self.n, f"{what} runs past the end of the buffer")
        self.check(at % align == 0, f"{what} is misaligned")
        self.end = max(self.end, at + size)

    def u32(self, at: int) -> int:
        return struct.unpack_from("<I", self.buf, at)[0]

    def offset(self, at: int, what: str) -> int:
        self.span(at, 4, 4, what)
        o = self.u32(at)
        self.check(0 < o < 1 << 31, f"{what} is not a forward offset")
        self.check(at + o < self.n, f"{what} points past the end of the buffer")
        return at + o

    def vector(self, at: int, elem: int, what: str, align: int = 1) -> tuple[int, int]:
        """(first element, count) of the vector whose offset is at `at`; its elements
        must be aligned to `align`."""
        v = self.offset(at, what)
        self.span(v, 4, 4, f"{what}'s length")
        count = self.u32(v)
        self.span(v + 4, count * elem, align if count else 1, what)  # an empty vector has no element to align
        return v + 4, count

    def string(self, at: int, what: str) -> None:
        start, count = self.vector(at, 1, what)
        self.span(start + count, 1, 1, f"{what}'s terminator")
        self.check(self.buf[start + count] == 0, f"{what} is not NUL-terminated")

    def table(self, pos: int, name: str, depth: int) -> None:
        self.check(depth < MAX_DEPTH, "tables nest too deep")
        self.span(pos, 4, 4, f"table {name}")
        vt = pos - struct.unpack_from("<i", self.buf, pos)[0]
        self.span(vt, 4, 2, f"table {name}'s vtable")
        vsize, tsize = struct.unpack_from("<HH", self.buf, vt)
        self.check(vsize >= 4 and vsize % 2 == 0, f"table {name}'s vtable size {vsize}")
        self.span(vt, vsize, 2, f"table {name}'s vtable")
        self.span(pos, tsize, 1, f"table {name}")
        slot = 0

        def field_at(i: int) -> int:
            return struct.unpack_from("<H", self.buf, vt + 4 + 2 * i)[0] if 4 + 2 * i < vsize else 0

        for field, ftype in self.s.tables[name]:
            what = f"{name}.{field}"
            if ftype in self.s.unions:
                tv, vv = field_at(slot), field_at(slot + 1)
                slot += 2
                kind = 0
                if tv:
                    self.check(tv + 1 <= tsize, f"{what}_type lies outside its table")
                    self.span(pos + tv, 1, 1, f"{what}_type")
                    kind = self.buf[pos + tv]
                if kind == 0:
                    self.check(not vv, f"{what} has a value but no type")
                    continue
                members = self.s.unions[ftype]
                self.check(kind <= len(members), f"{what} has an unknown type {kind}")
                if vv:
                    self.check(vv + 4 <= tsize, f"{what} lies outside its table")
                    self.table(self.offset(pos + vv, what), members[kind - 1], depth + 1)
                continue
            voff = field_at(slot)
            slot += 1
            if not voff:
                continue
            at = pos + voff
            base = self.s.enums.get(ftype, ftype)
            if base in SCALARS or ftype in self.s.structs:
                size, align = (SCALARS[base],) * 2 if base in SCALARS else self.s.structs[ftype]
                self.check(voff + size <= tsize, f"{what} lies outside its table")
                self.span(at, size, align, what)
                continue
            self.check(voff + 4 <= tsize, f"{what} lies outside its table")
            if ftype == "string":
                self.string(at, what)
            elif ftype.startswith("["):
                elem = self.s.enums.get(ftype[1:-1], ftype[1:-1])
                if elem in SCALARS or elem in self.s.structs:
                    size, align = (SCALARS[elem],) * 2 if elem in SCALARS else self.s.structs[elem]
                    self.vector(at, size, what, align)
                else:
                    start, count = self.vector(at, 4, what)
                    for i in range(count):
                        if elem == "string":
                            self.string(start + 4 * i, f"{what}[{i}]")
                        else:
                            self.table(self.offset(start + 4 * i, f"{what}[{i}]"), elem, depth + 1)
            else:
                self.table(self.offset(at, what), ftype, depth + 1)


def verify(buf: bytes, root: str, schema: Schema, identifier: bytes | None = None) -> int:
    """Raises VerifyError unless `buf` is a well-formed FlatBuffer with root table `root`
    (and file identifier `identifier`); returns how far into `buf` its objects reach."""
    v = _Verifier(buf, schema)
    v.span(0, 8 if identifier else 4, 4, "the root offset")
    if identifier is not None:
        v.check(buf[4:8] == identifier, f"the file identifier is not {identifier.decode()}")
    v.table(v.offset(0, "the root offset"), root, 0)
    return v.end


@cache
def daemon_schema(schema_dir: Path) -> Schema:
    return parse_schema(*((schema_dir / f).read_text() for f in ("measure.fbs", "daemon.fbs")))
