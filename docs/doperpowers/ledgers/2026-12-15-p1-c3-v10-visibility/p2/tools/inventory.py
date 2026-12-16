"""Static inventory of every raise site in python/palladion (tests excluded).

Usage: python3 -I inventory.py <repo-root> <out.json>
One row per raise statement: file, qualname, line, exception callee, code or clause when
literal, and the message template (the first argument unparsed, f-string holes as {}).
"""
import ast, json, sys
from pathlib import Path

CODE_CALLEES = {"DiagnosticError", "_diagnostic", "bake._diagnostic", "IdiomError", "idioms.IdiomError",
                "RequestRefused", "SolveRefused"}
SKIP = ("schema_fb.py", "wire_fb.py", "jobs_fb.py")


def dotted(n):
    if isinstance(n, ast.Name):
        return n.id
    if isinstance(n, ast.Attribute):
        d = dotted(n.value)
        return f"{d}.{n.attr}" if d else n.attr
    if isinstance(n, ast.Subscript):
        d = dotted(n.value)
        s = n.slice
        if isinstance(s, ast.Constant):
            return f"{d}[{s.value!r}]"
        return f"{d}[...]"
    if isinstance(n, ast.Call):
        return dotted(n.func) + "(...)"
    return None


def template(node):
    if node is None:
        return ""
    if isinstance(node, ast.Constant) and isinstance(node.value, str):
        return node.value
    if isinstance(node, ast.JoinedStr):
        out = []
        for v in node.values:
            out.append(v.value if isinstance(v, ast.Constant) else "{}")
        return "".join(out)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
        return template(node.left) + template(node.right)
    try:
        return "<" + ast.unparse(node)[:80] + ">"
    except Exception:
        return "<?>"


class V(ast.NodeVisitor):
    def __init__(self, rel, consts):
        self.rel, self.stack, self.rows, self.consts = rel, [], [], consts

    def _scope(self, node):
        self.stack.append(node.name)
        self.generic_visit(node)
        self.stack.pop()

    visit_FunctionDef = visit_AsyncFunctionDef = visit_ClassDef = _scope

    def visit_Lambda(self, node):
        self.stack.append("<lambda>")
        self.generic_visit(node)
        self.stack.pop()

    def visit_Raise(self, node):
        exc = node.exc
        row = {"file": self.rel, "qualname": ".".join(self.stack) or "<module>", "line": node.lineno,
               "callee": None, "code": None, "clause": None, "template": "", "form": "call"}
        if exc is None:
            row["form"] = "reraise"
        elif isinstance(exc, ast.Call):
            row["callee"] = dotted(exc.func)
            args = exc.args
            if row["callee"] in CODE_CALLEES and args:
                a0 = args[0]
                if isinstance(a0, ast.Constant):
                    row["code"] = a0.value
                elif isinstance(a0, ast.Name):
                    row["code"] = self.consts.get(a0.id, "$" + a0.id)
                else:
                    row["code"] = "<" + ast.unparse(a0) + ">"
                row["template"] = template(args[1] if len(args) > 1 else None)
            elif row["callee"] == "_inadmissible" and args:
                row["clause"] = args[0].value if isinstance(args[0], ast.Constant) else None
                row["template"] = template(args[2] if len(args) > 2 else None)
            else:
                row["template"] = template(args[0] if args else None)
        else:
            row["form"] = "object"
            row["callee"] = dotted(exc)
        row["template"] = row["template"][:200]
        self.rows.append(row)
        self.generic_visit(node)


def main(root, out):
    root = Path(root)
    pkg = root / "python" / "palladion"
    rows = []
    for p in sorted(pkg.rglob("*.py")):
        rel = p.relative_to(root / "python").as_posix()
        if "/tests/" in rel or p.name in SKIP:
            continue
        tree = ast.parse(p.read_text(), filename=rel)
        consts = {}
        for n in tree.body:
            if isinstance(n, ast.Assign) and len(n.targets) == 1 and isinstance(n.targets[0], ast.Name) \
                    and isinstance(n.value, ast.Constant) and isinstance(n.value.value, str):
                consts[n.targets[0].id] = n.value.value
        v = V(rel, consts)
        v.visit(tree)
        rows += v.rows
    Path(out).write_text(json.dumps(rows, indent=0))
    print(len(rows), "raise sites")


if __name__ == "__main__":
    main(*sys.argv[1:])
