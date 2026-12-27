"""Groups for study 18. Each film has equal weight. No class is charged either side twice."""
import argparse
from collections import Counter
import json
from pathlib import Path
from statistics import mean

FILMS = "down_landscape lens_aperture before_play after_rain saddle hub_gear reading_room container_port".split()
LIGHT = ("Lamps", "Sky/fill", "Sky keys", "Mirrors")


def group(name):
    kind, _, code = name.partition("#")
    p = code.partition(".")[2]
    if kind.startswith(("engine.lamp", "engine.many_lamps", "engine.placed_light")):
        return LIGHT[0]
    if kind in ("engine.sky_light", "engine.sky_now"):
        return LIGHT[1]
    if kind == "engine.key_light":
        return LIGHT[2]
    if kind in ("engine.mirror_rays", "engine.sky_mirror") or p.startswith("mirror."):
        return LIGHT[3]
    if kind == "engine.scene_rays":
        return "Ray scene"
    if "_rays" in kind:
        return "Ray shapes"
    if kind.startswith(("engine.surfaces", "engine.key_surfaces")):
        if ".under" in kind or ".front" in kind:
            return "Other surfaces"
        if p == "opaque":
            return "Raster"
        if p == "surfaces left":
            return "Many triangles"
        if p == "surfaces":
            return "Single triangle"
        return "Surface setup"
    if kind.startswith("engine.materials"):
        return "Route" if p == "find materials" else "Author" if p == "materials" else "Material setup"
    if kind.startswith("engine.lit3d"):
        return "Apply" if p == "resolve" else "Apply left" if p == "resolve left" else "Shade setup"
    if p.startswith("shutter."):
        if p.startswith("shutter.glass."):
            return "Glass"
        if p.startswith("shutter.search"):
            return "Search"
        if p in ("shutter.moved0", "shutter.moved1"):
            return "Motion"
        if p in ("shutter.picture", "shutter.overlays", "shutter.codes"):
            return p[8:].capitalize()
        return "Shutter setup"
    if "2d" in kind or kind.startswith("engine.overlay"):
        return "2D"
    if kind.startswith("package."):
        return "Effects"
    if kind.startswith(("engine.out", "engine.finish", "engine.glow")):
        return "Finish and codes"
    return "Other"


def rows(path, mhz=0, detail=False):
    data = [json.loads(line) for line in path.read_text().splitlines()]
    assert data and len({r["f"] for r in data}) == len(data), path
    all_passes = Counter()
    result = Counter()
    for r in data:
        rate = r["mhz"] / mhz if mhz else 1.
        assert rate > 0, path
        for name, us in r["p"].items():
            ms = us * rate / (1000 * len(data))
            result[group(name)] += ms
            all_passes[name] += ms
    result["Total"] = sum(result.values())
    result["Light"] = sum(result[g] for g in LIGHT)
    result["Rest"] = result["Total"] - result["Light"]
    result["Chain"] = sum(result[g] for g in ("Single triangle", "Many triangles", "Route", "Author", "Motion", "Apply", "Apply left"))
    result["Frames"] = len(data)
    result["MHz"] = mean(r["mhz"] for r in data)
    result["W"] = mean(r["mw"] for r in data) / 1000
    result["Retries"] = sum(r["again"] for r in data)
    result["GPU raw"] = mean(r["gpu"] for r in data) / 1000
    if detail:
        result.update(all_passes)
    return result


def table(d, digits):
    print("| ms | " + " | ".join(d) + " | mean |")
    print("|---|" + "---:|"*(1+len(d)))
    keys = set().union(*d.values())
    fixed = ["Frames", "Retries", "MHz", "W", "GPU raw", "Total", "Light", "Rest", "Chain"]
    for key in fixed + sorted(keys.difference(fixed), key=lambda k: -sum(r[k] for r in d.values())):
        x = [r[key] for r in d.values()]
        print("| " + key + " | " + " | ".join(f"{v:.{digits}f}" for v in x + [mean(x)]) + " |")


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("directory", type=Path)
    p.add_argument("--mhz", type=float, default=0, help="linear clock projection, NOT measured time")
    p.add_argument("--digits", type=int, default=2)
    p.add_argument("--detail", action="store_true")
    p.add_argument("--films", nargs="+", default=FILMS)
    args = p.parse_args()
    table({f: rows(args.directory / (f + ".jsonl"), args.mhz, args.detail) for f in args.films}, args.digits)
