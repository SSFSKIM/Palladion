"""Literal sizes of Axes/NumberPlane in the owner's scripts (numbers only): x_length, y_length, range spans and steps."""
import ast, os, re, sys, statistics, json
from pathlib import Path
ROOT = Path(os.path.expanduser("~/.local/share/palladion-manim-ref"))
names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (ROOT / "INDEX.md").read_text(), re.M)))
seen = set()
vals = {k: [] for k in ("Axes.x_length", "Axes.y_length", "Axes.x_span", "Axes.y_span", "Axes.x_ticks",
                        "NumberPlane.x_span", "NumberPlane.y_span", "NumberPlane.x_step", "NumberPlane.y_step",
                        "NumberPlane.x_length", "NumberPlane.y_length", "NumberPlane.faded_line_ratio",
                        "plot.x_span_frac")}
def num(e):
    try:
        v = ast.literal_eval(e)
        return float(v) if isinstance(v, (int, float)) else None
    except Exception:
        try:
            return float(eval(compile(ast.Expression(e), "", "eval"), {"__builtins__": {}}, {"PI": 3.141592653589793, "TAU": 6.283185307179586}))
        except Exception:
            return None
def rng(e):
    if isinstance(e, (ast.List, ast.Tuple)):
        xs = [num(x) for x in e.elts]
        if len(xs) >= 2 and xs[0] is not None and xs[1] is not None:
            return xs
    return None
for v in names:
    sd = ROOT / v / "source"
    for p in sorted(sd.glob("*.py")):
        src = p.read_text(errors="replace")
        if src in seen: continue
        seen.add(src)
        try: tree = ast.parse(src)
        except Exception: continue
        for n in ast.walk(tree):
            if not isinstance(n, ast.Call): continue
            f = n.func
            cn = f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None
            kw = {k.arg: k.value for k in n.keywords if k.arg}
            if cn in ("Axes", "NumberPlane", "ComplexPlane"):
                c = "Axes" if cn == "Axes" else "NumberPlane"
                xr = rng(kw.get("x_range")) if "x_range" in kw else (rng(n.args[0]) if n.args else None)
                yr = rng(kw.get("y_range")) if "y_range" in kw else (rng(n.args[1]) if len(n.args) > 1 else None)
                if xr: vals[c + ".x_span"].append(xr[1] - xr[0])
                if yr: vals[c + ".y_span"].append(yr[1] - yr[0])
                if c == "NumberPlane":
                    if xr and len(xr) > 2 and xr[2]: vals[c + ".x_step"].append(xr[2])
                    if yr and len(yr) > 2 and yr[2]: vals[c + ".y_step"].append(yr[2])
                    if "faded_line_ratio" in kw and num(kw["faded_line_ratio"]) is not None:
                        vals[c + ".faded_line_ratio"].append(num(kw["faded_line_ratio"]))
                if c == "Axes" and xr and len(xr) > 2 and xr[2]:
                    vals["Axes.x_ticks"].append((xr[1] - xr[0]) / xr[2])
                for k in ("x_length", "y_length"):
                    if k in kw and num(kw[k]) is not None:
                        vals[c + "." + k].append(num(kw[k]))
def q(xs):
    xs = sorted(xs)
    if not xs: return None
    return {"n": len(xs), "p10": xs[len(xs)//10], "median": statistics.median(xs), "p90": xs[(9*len(xs))//10], "max": xs[-1]}
print(json.dumps({k: q(v) for k, v in vals.items()}, indent=1))
