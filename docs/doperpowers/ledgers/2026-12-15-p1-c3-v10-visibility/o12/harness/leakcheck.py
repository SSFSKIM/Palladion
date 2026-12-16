"""leakcheck.py REPO_TREE DIR...: the oracle's exact leak check (`host_literals`, `exact_leak` from
tests/parity/oracle/run.py, loaded by AST) over every file under DIR (macOS `._*` files skipped). Another machine's
literals are added from the environment (LEAK_EXTRA_SUBS, LEAK_EXTRA_WORDS: comma-separated), never written here."""
import ast, json, os, re, sys, tempfile
from pathlib import Path
REPO = Path(sys.argv[1])
src = ast.parse((REPO / "tests/parity/oracle/run.py").read_text())
ns = {"REPO": REPO, "Path": Path, "tempfile": tempfile, "re": re, "os": os, "json": json, "__file__": str(REPO / "tests/parity/oracle/run.py")}
for n in src.body:
    if isinstance(n, ast.FunctionDef) and n.name in ("host_literals", "exact_leak") or \
            isinstance(n, ast.Assign) and any(getattr(t, "id", "") == "_GENERIC_NAMES" for t in n.targets):
        exec(compile(ast.Module([n], []), "run.py", "exec"), ns)
subs, words = ns["host_literals"]()
subs = sorted(set(subs) | {x for x in os.environ.get("LEAK_EXTRA_SUBS", "").split(",") if x})
words = sorted(set(words) | {x for x in os.environ.get("LEAK_EXTRA_WORDS", "").split(",") if x})
lit = (subs, words)
bad = n = 0
for d in sys.argv[2:]:
    for f in sorted(Path(d).rglob("*")):
        if not f.is_file() or f.name.startswith("._"):
            continue
        n += 1
        t = f.read_text(errors="replace")
        hit = ns["exact_leak"](t, lit)
        if hit is None and f.suffix in (".json", ".jsonl"):
            vals = []
            for line in (t.splitlines() if f.suffix == ".jsonl" else [t]):
                try:
                    vals.append(json.loads(line))
                except ValueError:
                    pass
            hit = ns["exact_leak"](vals, lit)
        if hit:
            bad += 1
            print("LEAK", f, hit[:200])
print(f"checked {n} files, {bad} with a leak; literals: {len(subs)} substrings, {len(words)} words")
