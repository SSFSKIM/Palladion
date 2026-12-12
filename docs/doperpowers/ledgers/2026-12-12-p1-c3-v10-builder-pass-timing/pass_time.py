"""The Python side's one pass of a scene script, split in three, timed in a fresh interpreter (V10 for C3, 2026-12-12).

    python3 -I pass_time.py SCRIPT WIRE_OUT T0_NS

T0_NS is the parent's time.monotonic_ns() just before it started this process (CLOCK_MONOTONIC is system-wide on
Linux, so the two clocks agree). Prints one JSON line: the import phase (interpreter start, then the script's leading
top-level imports and sys.path lines, as the script runs them), the construction (the rest of the script's top level,
its `if __name__ == "__main__":` block left out, then the argument of its `palladion.run(...)` evaluated: `scene` or
`build()`), and to_wire() (the compile); the modules each phase newly imported, by top-level name; the wire's size."""
import time
T_IN = time.monotonic_ns()
import ast, json, sys  # noqa: E402

script, wire_out, t0 = sys.argv[1], sys.argv[2], int(sys.argv[3])
tree = ast.parse(open(script).read(), script)
body = [s for s in tree.body if not (isinstance(s, ast.If) and "__main__" in ast.unparse(s.test))]
main = next(s for s in tree.body if isinstance(s, ast.If) and "__main__" in ast.unparse(s.test))
arg = next(n.args[0] for n in ast.walk(main) if isinstance(n, ast.Call) and ast.unparse(n.func).endswith("run"))


def leading(s):
    return (isinstance(s, (ast.Import, ast.ImportFrom)) or (isinstance(s, ast.Expr) and isinstance(s.value, ast.Constant))
            or (isinstance(s, ast.Expr) and ast.unparse(s).startswith("sys.path")))


k = 0
while k < len(body) and leading(body[k]):
    k += 1
import __main__  # noqa: E402  the script runs as the main module would: its file, argv[0] and namespace
__main__.__file__ = script
ns = {"__name__": "__main__", "__file__": script, "__builtins__": __builtins__}
sys.argv = [script]
top = lambda: {m.split(".")[0] for m in sys.modules}
m0 = top()
exec(compile(ast.Module(body[:k], []), script, "exec"), ns)
T1 = time.monotonic_ns(); m1 = top()
exec(compile(ast.Module(body[k:], []), script, "exec"), ns)
scene = eval(compile(ast.Expression(arg), script, "eval"), ns)
T2 = time.monotonic_ns(); m2 = top()
ns["__pass_time_scene"] = scene
wire = eval(compile("__pass_time_scene.to_wire()", script, "eval"), ns)
T3 = time.monotonic_ns(); m3 = top()
open(wire_out, "wb").write(wire)
print(json.dumps({"start_to_main_ns": T_IN - t0, "imports_s": (T1 - t0) / 1e9, "construct_s": (T2 - T1) / 1e9,
                  "to_wire_s": (T3 - T2) / 1e9, "wire_bytes": len(wire), "modules_at_start": sorted(m0),
                  "imported_by_imports": sorted(m1 - m0), "imported_by_construct": sorted(m2 - m1),
                  "imported_by_to_wire": sorted(m3 - m2), "leading_statements": k}))
