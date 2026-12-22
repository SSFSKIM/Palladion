"""Writes fields.inc: every generated field function that is one builder call, as a row of the C table, with the schema module's digest."""
import ast, hashlib, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent; SRC = HERE.parents[2]/"python/palladion/ir/schema_fb.py"
KINDS = dict(Bool=0, Uint8=1, Uint16=2, Uint32=3, Uint64=4, Int8=5, Int16=6, Int32=7, Int64=8, Float32=9, Float64=10)
def row(fn):
    if len(fn.body) != 1: return None
    c = getattr(fn.body[0], "value", None)
    if not (isinstance(c, ast.Call) and isinstance(c.func, ast.Attribute) and isinstance(c.func.value, ast.Name) and c.func.value.id == "builder"): return None
    n, a, lit = c.func.attr, c.args, ast.literal_eval
    if n == "StartObject": return 13, lit(a[0]), 0, 0
    if n == "EndObject": return 14, 0, 0, 0
    if n == "StartVector" and isinstance(a[1], ast.Name): return 15, lit(a[0]), 0, lit(a[2])
    if n == "PrependUOffsetTRelativeSlot": return 11, lit(a[0]), 0, 0
    if n == "PrependStructSlot": return 12, lit(a[0]), 0, 0
    if n.startswith("Prepend") and n.endswith("Slot") and n[7:-4] in KINDS: return KINDS[n[7:-4]], lit(a[0]), lit(a[2]), 0
text = SRC.read_bytes(); out = [f'#define SCHEMA_PY "{hashlib.sha256(text).hexdigest()}"', "static const Row ROWS[] = {"]; seen = {}
for f in ast.parse(text).body:
    if isinstance(f, ast.FunctionDef) and (r := row(f)): seen[f.name] = r
for n, (k, s, d, al) in seen.items():
    out.append(f'  {{"{n}", {k}, {s}, {al}, ' + (f"{{.d = {float(d)!r}}}" if k == 10 else f"{{.f = {float(d)!r}f}}" if k == 9 else f"{{.i = {int(d)}}}") + "},")
(HERE/"fields.inc").write_text("\n".join(out) + "\n};\n"); print(len(seen), "field functions")
