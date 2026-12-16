"""For each raise site: the statement the admit switch would jump to (`jump`), whether the
raise ends its function (`tail`), and whether the enclosing function returns a value anywhere
(`returns_value`). Importable; `sites(root)` -> {(file, line): info}."""
import ast
from pathlib import Path

SKIP = ("schema_fb.py", "wire_fb.py", "jobs_fb.py")


def _after(parents, node):
    """The line of the first statement that runs after `node` is skipped: walk up through
    if/else bodies to the enclosing statement list and take the next sibling of the outermost
    `if` chain that holds the raise; None if the walk reaches a loop, try or function end."""
    child = node
    for par in reversed(parents):
        for field in ("body", "orelse", "finalbody", "handlers"):
            seq = getattr(par, field, None)
            if isinstance(seq, list) and child in seq:
                i = seq.index(child)
                if child is not node and i + 1 < len(seq):
                    return seq[i + 1].lineno, type(par).__name__
                if isinstance(par, ast.If):
                    if field == "body" and par.orelse and child is not node or field == "body" and par.orelse:
                        # the path the guard protects is the if's other branch (an elif tests on)
                        return par.orelse[0].lineno, "If-else"
                    break  # climb past the if
                if isinstance(par, (ast.FunctionDef, ast.AsyncFunctionDef)):
                    return None, "function"
                if child is node and i + 1 < len(seq):
                    return None, "unreachable-next"
                return None, type(par).__name__
        else:
            return None, "?"
        child = par
    return None, "module"


def sites(root):
    out = {}
    root = Path(root)
    for p in sorted((root / "python" / "palladion").rglob("*.py")):
        rel = p.relative_to(root / "python").as_posix()
        if "/tests/" in rel or p.name in SKIP:
            continue
        tree = ast.parse(p.read_text())
        stack = []

        def visit(n, parents, fn):
            if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)):
                fn = n
            if isinstance(n, ast.Raise):
                line, how = _after(parents, n)
                body = fn.body if fn is not None else []
                tail = fn is not None and any(s is n for s in body) and body[-1] is n
                rv = fn is not None and any(isinstance(x, ast.Return) and x.value is not None
                                            and not (isinstance(x.value, ast.Constant) and x.value.value is None)
                                            for x in ast.walk(fn))
                out[(rel, n.lineno)] = {"jump": line, "via": how, "tail": tail, "returns_value": rv,
                                        "end": n.end_lineno or n.lineno}
            for c in ast.iter_child_nodes(n):
                visit(c, parents + [n], fn)

        visit(tree, [], None)
    return out
