"""Where `import palladion` and a scene script's imports come from, and what the scene's build touches (V10 for C3,
2026-12-12). Not a timing: the hooks slow every import.

    python3 probe.py sites OUT.json                    every import statement run by `import palladion`
    python3 probe.py touch SCRIPT OUTDIR OUT.json      the script, its build through the daemon included, with the code
                                                       objects started after its leading imports recorded by file

sites: builtins.__import__ is wrapped; each call records its caller's file and line (the first frame outside
importlib), the name, fromlist and level, and the modules that first appeared in sys.modules during it and not during a
call nested in it (so each module is attributed to the statement that first imported it).
touch: sys.monitoring's PY_START, from the end of the script's leading imports to the end of the process's work
(palladion.run's build through the daemon, `--out OUTDIR`, no artifact flag); each code object reported once. A module
counts as touched when any code object whose file is its file starts. Blind to: a module only read for a name or
constant (no code of it runs), C functions called directly, and work done at import time (a registration), which the
leading imports ran before monitoring began."""
import builtins, json, sys

mode = sys.argv[1]


def caller():
    f = sys._getframe(2)
    while f is not None and (f.f_code.co_filename.startswith("<frozen") or "importlib" in f.f_code.co_filename):
        f = f.f_back
    return (f.f_code.co_filename, f.f_lineno, f.f_globals.get("__name__")) if f else (None, None, None)


if mode == "sites":
    calls, stack = [], []
    real = builtins.__import__

    def imp(name, globals=None, locals=None, fromlist=(), level=0):
        fn, ln, mod = caller()
        rec = {"name": name, "from": list(fromlist or ()), "level": level, "file": fn, "line": ln, "in": mod, "first": []}
        before = set(sys.modules)
        stack.append(set())
        try:
            return real(name, globals, locals, fromlist, level)
        finally:
            inner = stack.pop()
            new = set(sys.modules) - before
            rec["first"] = sorted(new - inner)
            if stack:
                stack[-1].update(new)
            if rec["first"] or True:
                calls.append(rec)
    m0 = set(sys.modules)
    builtins.__import__ = imp
    import palladion  # noqa: F401
    builtins.__import__ = real
    files = {k: getattr(v, "__file__", None) for k, v in sys.modules.items() if k not in m0}
    json.dump({"calls": calls, "modules": files, "at_start": sorted(m0)}, open(sys.argv[2], "w"))
    sys.exit(0)

import ast  # noqa: E402
script, outdir, outp = sys.argv[2], sys.argv[3], sys.argv[4]
tree = ast.parse(open(script).read(), script)
k = 0
lead = lambda s: (isinstance(s, (ast.Import, ast.ImportFrom)) or (isinstance(s, ast.Expr) and isinstance(s.value, ast.Constant))
                  or (isinstance(s, ast.Expr) and ast.unparse(s).startswith("sys.path")))
while k < len(tree.body) and lead(tree.body[k]):
    k += 1
import __main__  # noqa: E402
ns = {"__name__": "__main__", "__file__": script, "__builtins__": builtins}
__main__.__file__ = script
sys.argv = [script, "--out", outdir]
exec(compile(ast.Module(tree.body[:k], []), script, "exec"), ns)
after_imports = {k_: getattr(v, "__file__", None) for k_, v in sys.modules.items()}
seen = set()
M = sys.monitoring
TOOL = 3
M.use_tool_id(TOOL, "v10-touch")


def start(code, off):
    seen.add(code.co_filename)
    return M.DISABLE


M.register_callback(TOOL, M.events.PY_START, start)
M.set_events(TOOL, M.events.PY_START)
rc = 0
try:
    exec(compile(ast.Module(tree.body[k:], []), script, "exec"), ns)
except SystemExit as e:
    rc = e.code
M.set_events(TOOL, 0)
json.dump({"rc": rc, "after_imports": after_imports, "touched_files": sorted(seen),
           "modules_end": {k_: getattr(v, "__file__", None) for k_, v in sys.modules.items()}}, open(outp, "w"))
