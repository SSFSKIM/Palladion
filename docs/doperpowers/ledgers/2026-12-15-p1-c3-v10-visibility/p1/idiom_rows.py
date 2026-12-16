"""The compat table's rows at a SHA, read by AST (no import): name, section, family, check, receiver, access."""
import ast, json, sys
FIELDS = ["name", "section", "family", "cls", "counterpart", "check", "receiver", "access", "child", "form", "where"]
t = ast.parse(open(sys.argv[1]).read())
rows = []
for n in ast.walk(t):
    if isinstance(n, ast.Call) and getattr(n.func, "id", None) == "Row":
        d = {}
        for i, a in enumerate(n.args):
            try: d[FIELDS[i]] = ast.literal_eval(a)
            except Exception: d[FIELDS[i]] = None
        for k in n.keywords:
            try: d[k.arg] = ast.literal_eval(k.value)
            except Exception: d[k.arg] = None
        rows.append({k: d.get(k) for k in FIELDS if k != "form"})
json.dump(rows, open(sys.argv[2], "w"), indent=0)
import collections
print(len(rows), collections.Counter(r["check"] for r in rows))
print(collections.Counter((r["receiver"], r["access"]) for r in rows if r["check"] == "raise").most_common(30))
