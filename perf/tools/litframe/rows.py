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
    if kind in ("engine.mirror_rays", "engine.mirror_record", "engine.sky_mirror") or p.startswith("mirror."):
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
    lines = [json.loads(line) for line in path.read_text().splitlines()]
    data = [r for r in lines if not r.get("replay")]
    replay = [r for r in lines if r.get("replay")]
    if replay:
        assert [r["f"] for r in data] == [r["f"] for r in replay], path
    assert data and len({r["f"] for r in data}) == len(data), path
    all_passes = Counter()
    extras = Counter()
    result = Counter()
    for r in data:
        rate = r["mhz"] / mhz if mhz else 1.
        assert rate > 0, path
        # Node numbers are graph order: first visible view before second and hidden.
        # Grafted nodes have an offset, and can come before this frame's resolve.
        heads = {}
        for name in r["p"]:
            if "@" in name:
                continue
            kind, _, code = name.partition("#")
            if kind.startswith(("engine.surfaces.wide", "engine.materials.wide", "engine.lit3d")):
                number = int(code.partition(".")[0])
                heads[kind] = min(number, heads.get(kind, number))
        for label, us in r["p"].items():
            ms = us * rate / (1000 * len(data))
            name, _, offset = label.partition("@")
            kind, _, code = name.partition("#")
            category = group(name)
            result[category] += ms
            all_passes[label] += ms
            if offset and category not in LIGHT:
                extras["Neighbour, not light"] += ms
                if kind.startswith(("engine.surfaces", "engine.materials")):
                    extras["Neighbour views"] += ms
                    extras["Neighbour " + ("surfaces" if "surfaces" in kind else "materials")] += ms
                    extras["Views at " + offset] += ms
            if not offset and kind in heads and int(code.partition(".")[0]) == heads[kind]:
                extras["First"] += ms
                extras["First " + ("surfaces" if "surfaces" in kind else "shade" if "lit3d" in kind else "materials")] += ms
                if category == "Raster":
                    extras["First raster"] += ms
        for key, (w, h, additional, asking) in r.get("mirrors", {}).items():
            if key.startswith("engine.mirror_record#"):
                extras["Mirror record extra"] += additional / len(data)
                grid = max(1, min(4, (min(w, h) + 270) // 540))
                places = ((w + grid - 1)//grid)*((h + grid - 1)//grid)
                extras["Mirror record requests %"] += 100*asking / (len(data)*places)
    result["Total"] = sum(result.values())
    result["Light"] = sum(result[g] for g in LIGHT)
    result["Rest"] = result["Total"] - result["Light"]
    result["Chain"] = sum(result[g] for g in ("Single triangle", "Many triangles", "Route", "Author", "Motion", "Apply", "Apply left"))
    result["Frames"] = len(data)
    result["MHz"] = mean(r["mhz"] for r in data)
    result["W"] = mean(r["mw"] for r in data) / 1000
    result["Retries"] = sum(r["again"] for r in data)
    result["GPU raw"] = mean(r["gpu"] for r in data) / 1000
    result.update(extras)
    result["Without neighbours"] = result["Rest"] - result["Neighbour, not light"]
    if replay:
        result["Whole raw"] = mean(r["gpu"] for r in replay) / 1000
        result["Whole MHz"] = mean(r["mhz"] for r in replay)
        result["Whole retries"] = sum(r["again"] for r in replay)
        result["Whole"] = mean(r["gpu"] * (r["mhz"]/mhz if mhz else 1) for r in replay) / 1000
        result["Stamped"] = mean(r["gpu"] * (r["mhz"]/mhz if mhz else 1) for r in data) / 1000
        result["Stamp delta"] = result["Stamped"] - result["Whole"]
        result["Unattributed"] = result["Stamped"] - result["Total"]
    if detail:
        result.update(all_passes)
    return result


def table(d, digits):
    print("| ms | " + " | ".join(d) + " | mean |")
    print("|---|" + "---:|"*(1+len(d)))
    keys = set().union(*d.values())
    fixed = ["Frames", "Retries", "MHz", "W", "GPU raw", "Whole raw", "Whole retries", "Whole MHz",
             "Stamped", "Whole", "Stamp delta", "Unattributed", "Total", "Light", "Rest", "Without neighbours",
             "Neighbour views", "First", "Chain"]
    fixed = [key for key in fixed if key in keys]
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
