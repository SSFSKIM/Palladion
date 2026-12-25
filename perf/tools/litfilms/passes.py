"""Study 16: a film's passes, from pld-lit-film's lines.   python3 passes.py OUT.jsonl... [--each]"""
import collections, json, statistics, sys

# What a pass is for, by the node's kind and the pass's name.
def group(name):
    kind, _, rest = name.partition("#")
    part = rest.partition(".")[2]
    if kind == "engine.lamp_shares" or kind == "engine.lamp_shares.from_first": return "lamps' shares"
    if kind == "engine.key_light": return "sky: key views"
    if kind == "engine.sky_light": return "sky: the frame's"
    if kind == "engine.sky_now": return "sky: what moves"
    if kind.startswith("engine.") and "rays" in kind: return "structures for rays"
    if kind.startswith("engine.surfaces.front"): return "surfaces: glass"
    if kind.startswith("engine.surfaces.under"): return "surfaces: under"
    if kind.startswith("engine.surfaces") or kind == "engine.key_surfaces": return "surfaces"
    if kind.startswith("engine.lit3d"): return "shading"
    if kind.startswith("engine.materials"): return "authors' materials"
    if kind.startswith("package."): return "authors' effects"
    if kind == "engine.shutter.glass": return "glass over the shutter"
    if kind.startswith("engine.shutter"): return "blur: motion and lookup"
    if kind.startswith("engine.overlay") or "2d" in kind: return "2D"
    if kind.startswith("engine.finish") or kind.startswith("engine.glow") or "finish" in kind: return "finish"
    if kind.startswith("engine.out"): return "output"
    if kind in ("engine.expr_surface", "engine.rows", "engine.copies") or "expr" in kind: return "formulas, rows, copies"
    return kind

def film(path):
    rows = [json.loads(l) for l in open(path)]
    n = len(rows)
    total, each = collections.Counter(), collections.Counter()
    for r in rows:
        for name, us in r["p"].items():
            total[group(name)] += us / 1e3 / n
            kind, _, rest = name.partition("#")
            each[kind + "." + rest.partition(".")[2]] += us / 1e3 / n
    whole = sum(total.values())
    span = rows[-1]["at"] - rows[0]["at"]
    joules = (rows[-1]["mj"] - rows[0]["mj"]) / 1e3
    return dict(frames=n, ms=whole, median=statistics.median(sum(r["p"].values()) / 1e3 for r in rows), gpu=sum(r["gpu"] for r in rows) / 1e3 / n,
                watts=joules / span if span else 0, mhz=statistics.mean(r["mhz"] for r in rows), groups=total, each=each)

if __name__ == "__main__":
    films = {p.split("/")[-1].removesuffix(".jsonl"): film(p) for p in sys.argv[1:] if not p.startswith("--")}
    names = sorted({g for f in films.values() for g in f["groups"]}, key=lambda g: -sum(f["groups"][g] for f in films.values()))
    print("| ms a frame, mean | " + " | ".join(films) + " |\n|---|" + "---:|" * len(films))
    for key, form in (("frames", "{:.0f}"), ("ms", "{:.2f}"), ("median", "{:.2f}"), ("gpu", "{:.2f}"), ("watts", "{:.1f}"), ("mhz", "{:.0f}")):
        print(f"| *{key}* | " + " | ".join(form.format(f[key]) for f in films.values()) + " |")
    for g in names: print(f"| {g} | " + " | ".join(f"{f['groups'][g]:.2f}" for f in films.values()) + " |")
    if "--each" in sys.argv:
        print()
        names = sorted({g for f in films.values() for g in f["each"]}, key=lambda g: -sum(f["each"][g] for f in films.values()))
        for g in names[:90]: print(f"| {g} | " + " | ".join(f"{f['each'][g]:.3f}" for f in films.values()) + " |")
