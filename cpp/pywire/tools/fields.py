"""Writes the field table the compiled writer is built with, from the SDK's committed `schema_fb.py`.

    python3 fields.py <schema_fb.py> <out.inc>

Every generated function whose body is one call on its builder (`ClipAddInterval`, `ClipStart`, `ClipEnd`,
`TrackStartClipsVector`, ...) becomes a row: its name, what the call does, and the numbers it does it with. The functions
that do more (`CreateVec3`) stay Python and call the builder. The table carries the SHA-256 of the module it was read
from: `palladion.ir.builder` uses the compiled writer only beside that very module, so one built before a schema change
is never used after it. Run by the build (cpp/pywire/CMakeLists.txt); the output is not committed.
"""
import ast
import hashlib
import sys
from pathlib import Path

SCALARS = ("Bool", "Uint8", "Uint16", "Uint32", "Uint64", "Int8", "Int16", "Int32", "Int64", "Float32", "Float64")


def row(fn: ast.FunctionDef):
    """(operation, slot or count, default, alignment) of a function that is one call on `builder`, else None."""
    call = getattr(fn.body[0], "value", None) if len(fn.body) == 1 else None
    if not (isinstance(call, ast.Call) and isinstance(call.func, ast.Attribute)
            and isinstance(call.func.value, ast.Name) and call.func.value.id == "builder"):
        return None
    name, args, lit = call.func.attr, call.args, ast.literal_eval
    if name == "StartObject":
        return "StartObject", lit(args[0]), 0, 0
    if name == "EndObject":
        return "EndObject", 0, 0, 0
    if name == "StartVector":
        return "StartVector", lit(args[0]), 0, lit(args[2])
    if name in ("PrependUOffsetTRelativeSlot", "PrependStructSlot"):
        if lit(args[2]) != 0:
            raise SystemExit(f"{fn.name}: an offset field with a default other than 0")
        return ("OffsetSlot" if name[7] == "U" else "StructSlot"), lit(args[0]), 0, 0
    if name.startswith("Prepend") and name.endswith("Slot") and name[7:-4] in SCALARS:
        if lit(args[2]) is None:  # an optional scalar has no default to leave out: a snapshot's alone, which no SDK writes
            return None
        return name[7:-4], lit(args[0]), lit(args[2]), 0
    raise SystemExit(f"{fn.name}: builder.{name} is not a call the compiled writer knows: teach fields.py and module.cpp")


def table(module: bytes) -> str:
    rows = {f.name: r for f in ast.parse(module).body if isinstance(f, ast.FunctionDef) and (r := row(f))}
    if not rows:
        raise SystemExit("no field functions found: is this the module flatc wrote?")
    out = [f'constexpr const char* kSchemaModule = "{hashlib.sha256(module).hexdigest()}";', "constexpr Row kRows[] = {"]
    for name, (op, slot, default, alignment) in rows.items():
        number = f"{{.d = {float(default)!r}}}" if op.startswith("Float") else f"{{.i = {int(default)}}}"
        out.append(f'    {{"{name}", Op::{op}, {slot}, {alignment}, {number}}},')
    return "\n".join([*out, "};"]) + "\n"


if __name__ == "__main__":
    Path(sys.argv[2]).write_text(table(Path(sys.argv[1]).read_bytes()))
