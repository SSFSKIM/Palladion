"""Independent crude count: always_redraw/add_updater lambdas whose own body calls a curve maker, per unique top-level file."""
import ast, os, re
from pathlib import Path
from collections import Counter
ROOT = Path(os.path.expanduser("~/.local/share/palladion-manim-ref"))
names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (ROOT / "INDEX.md").read_text(), re.M)))
CURVES = {"plot", "plot_parametric_curve", "plot_polar_graph", "get_graph", "ParametricFunction", "FunctionGraph",
          "ImplicitFunction", "plot_implicit_curve", "get_area"}
seen = set(); c = Counter(); files = Counter()
for v in names:
    for p in sorted((ROOT / v / "source").glob("*.py")):
        src = p.read_text(errors="replace")
        if src in seen or p.name == "scene_checks.py": continue
        seen.add(src)
        try: t = ast.parse(src)
        except Exception: continue
        hit = Counter()
        for n in ast.walk(t):
            if isinstance(n, ast.Call):
                f = n.func
                cn = f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None
                if cn in ("always_redraw", "add_updater") and n.args and isinstance(n.args[0], ast.Lambda):
                    inner = {(x.func.id if isinstance(x.func, ast.Name) else x.func.attr if isinstance(x.func, ast.Attribute) else None)
                             for x in ast.walk(n.args[0]) if isinstance(x, ast.Call)}
                    if inner & CURVES:
                        hit[cn] += 1
                if cn in CURVES:
                    hit["any curve call"] += 1
        for k, v2 in hit.items():
            c[k] += v2; files[k] += 1
print("occurrences", dict(c)); print("files", dict(files)); print("unique top-level files", len(seen))
