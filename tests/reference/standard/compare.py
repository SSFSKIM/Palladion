#!/usr/bin/env python3
"""The engine's picture of a frame against the exact one (docs/doperpowers/plans/2026-12-24-p1-c9-exact-renderer.md).

    compare.py EXACT_DIR ENGINE.png [--confirm DIR] [--out DIR] [--name NAME] [--look-at place|pixel]
    compare.py --table RESULT.json [RESULT.json ...]

EXACT_DIR is what `pld-exact-frame` writes: `picture.f32` (RGB, sRGB-encoded, 0 to 1, not rounded),
`error.f32` (the standard error of each value, in codes) and `record.json`. A difference is the engine's
code less the exact value in codes, so up to half a code of it is the engine's rounding.

A pixel is *proven* where the error of its three values is within the record's tolerance. Only proven
pixels are measured; with more than 1% unproven there is no verdict. A difference is *real* where it is
over a code and more than rounding and four standard errors explain, the record's change at half the step
counted as one more error; `redraw.u8` marks those pixels for `pld-exact-frame --only redraw.u8 --samples-times 4
--seed OTHER`, whose directory given as --confirm replaces them, and the report then speaks of what is left. *Asked
again* says how many of the real pixels that second draw covers, and *open* are pixels that were real at first and
that the second draw leaves unproven: while there are any there is no verdict.

Root `I4` puts light through the look at each place of a pixel and averages the pictures. Engines up to the fiftieth
landing averaged a pixel's light first; exact pictures by that rule judge them alone, and `--look-at pixel` asks for it.
"""
import argparse
import json
import subprocess
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "parity"))
from measure import read_png, write_png  # noqa: E402

UNPROVEN_MOST = 0.01  # of the pixels: beyond it no verdict
SIGMAS = 4.0
OVER = (1, 2, 4, 8)
CELL = 16  # pixels: the cells by which places are gathered
# What a record says of the picture that it defines, and not of how well it is drawn: a second draw has to agree in it.
SAME = ("package", "frame", "width", "height", "shutter", "angle", "instants", "look", "renderer", "held_at_opening", "left_out",
        "fill_reach", "fill_lean", "fill_whole", "sky_sent_on", "fill_rule", "sent_light_places", "color_past_range", "mirror", "mirror_steps", "look_at", "card_paths",
        "formula_finer", "primaries", "output", "finish")


def read_f32(path):
    """Little-endian float32s as they lie, or packed beside that name as `.zst`, which is how pictures are kept."""
    if path.exists():
        return np.fromfile(path, dtype="<f4").astype(np.float64)
    packed = path.with_name(path.name + ".zst")
    if not packed.exists():
        raise SystemExit(f"{path} isn't there")
    return np.frombuffer(subprocess.run(["zstd", "-dcq", packed], check=True, capture_output=True).stdout, dtype="<f4").astype(np.float64)


def read_exact(directory, look="place", old_fill=False):
    """Its picture, error and record, by the engine's rule: a picture by `I4` has the one by the other rule beside it."""
    directory = Path(directory)
    record = json.loads((directory / "record.json").read_text())
    names = ("picture.f32", "error.f32")
    if (look_at(record), look) == ("place", "pixel") and list(directory.glob("picture_pixel.f32*")):
        record["look_at"], names = "pixel", ("picture_pixel.f32", "error_pixel.f32")
    if look_at(record) not in (None, look):
        raise SystemExit(f"{directory} has the look at each {look_at(record)}, and the engine is judged by the look at each {look}")
    if "fill_lean" in record and not old_fill:
        raise SystemExit(f"{directory} was drawn by the fill as it was before the 52nd, worked out from the lamps; engines from then on have "
                         "it measured. Draw it anew from a package of today, or say --old-fill for an engine of that time")
    shape = (record["height"], record["width"], 3)
    arrays = []
    for name in names:
        a = read_f32(directory / name)
        if a.size != np.prod(shape):
            raise SystemExit(f"{directory / name} has {a.size} values, {np.prod(shape)} wanted")
        arrays.append(a.reshape(shape))
    return arrays[0] * 255, arrays[1], record


def look_at(record):
    """Where the picture's light went through the look; None for one without 3D, which has no look."""
    return record.get("look_at", "pixel") if "look" in record else None


def read_engine(path, record):
    a = read_png(path)
    if a.shape[2] == 4 and (a[..., 3] != 255).any():
        raise SystemExit(f"{path} is not opaque")
    if a.shape[:2] != (record["height"], record["width"]):
        raise SystemExit(f"{path} is {a.shape[1]}x{a.shape[0]}, the exact picture {record['width']}x{record['height']}")
    return a[..., :3].astype(np.float64)


def oklab(codes):
    """Ottosson's OKLab of sRGB codes, 0 to 255."""
    v = np.clip(codes / 255, 0, 1)
    linear = np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)
    lms = linear @ np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566],
                             [.0883024619, .2817188376, .6299787005]]).T
    return np.cbrt(lms) @ np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099],
                                    [.0259040371, .7827717662, -.8086757660]]).T


def flat(exact):
    """Where the exact picture changes by under 2 codes among a pixel and its eight neighbours: no edge."""
    p = np.pad(exact, ((1, 1), (1, 1), (0, 0)), mode="edge")
    near = np.stack([p[1 + y:p.shape[0] - 1 + y, 1 + x:p.shape[1] - 1 + x] for y in (-1, 0, 1) for x in (-1, 0, 1)])
    return ((near.max(0) - near.min(0)) < 2).all(-1)


def measures(d, lab, mask):
    """Of the pixels in `mask`: the signed mean, the RMS over channels, and the largest channel's spread."""
    if not mask.any():
        return None
    v, worst, lab = d[mask], np.abs(d[mask]).max(-1), lab[mask]
    return {
        "pixels": int(mask.sum()),
        "mean": [round(float(x), 4) for x in v.mean(0)],
        "rms": round(float(np.sqrt((v ** 2).mean())), 4),
        "p999": round(float(np.quantile(worst, .999)), 3),
        "max": round(float(worst.max()), 3),
        "over": {str(t): float((worst > t).mean()) for t in OVER},
        "oklab": {"mean": round(float(lab.mean()), 5), "p999": round(float(np.quantile(lab, .999)), 5),
                  "max": round(float(lab.max()), 5)},
    }


def places(d, real, most=8):
    """Where the real differences lie: neighbouring cells that hold any, joined, the heaviest first."""
    h, w = real.shape
    cells = {(int(y), int(x)) for y, x in zip(*(np.nonzero(real)[k] // CELL for k in (0, 1)))}
    out = []
    while cells:
        todo, group = [cells.pop()], []
        while todo:
            y, x = todo.pop()
            group.append((y, x))
            near = {(y + a, x + b) for a in (-1, 0, 1) for b in (-1, 0, 1)} & cells
            cells -= near
            todo += near
        mask = np.zeros_like(real)
        for y, x in group:
            mask[y * CELL:(y + 1) * CELL, x * CELL:(x + 1) * CELL] = True
        mask &= real
        ys, xs = np.nonzero(mask)
        v = d[mask]
        worst = np.abs(v).max(-1)
        k = int(worst.argmax())
        out.append({"box": [int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1], "pixels": len(v),
                    "mean": [round(float(c), 2) for c in v.mean(0)], "max": round(float(worst[k]), 2),
                    "at": [int(xs[k]), int(ys[k])], "weight": float((v ** 2).sum())})
    out.sort(key=lambda p: -p["weight"])
    return out[:most], len(out)


def step_error(record):
    """What half the step still changed, in codes: the RMS that the record gives for each kind of step, less what the
    two draws' own errors make of it. The largest single change is noise for the most part and is only printed."""
    steps = record.get("step_change")
    if not isinstance(steps, dict):
        return 0.0
    return max((max(0.0, v ** 2 - steps.get(f"{k}_noise", 0.0) ** 2) ** .5 for k, v in steps.items()
                if not k.endswith(("_largest", "_noise"))), default=0.0)


def judged(exact, error, engine, record):
    """The pixels that are proven, and those whose difference is real."""
    known = np.isfinite(error)  # a value whose error isn't known is not proven
    proven = (np.where(known, error, np.inf) <= record["tolerance"]).all(-1)
    d = np.abs(engine - exact)
    explained = .5 + SIGMAS * np.hypot(np.where(known, error, 0), step_error(record))
    return proven, proven & ((d > explained) & (d > 1)).any(-1)


def compare(exact_dir, engine_png, confirm=None, look="place", old_fill=False):
    exact, error, record = read_exact(exact_dir, look, old_fill)
    engine = read_engine(engine_png, record)
    drawn = np.zeros(exact.shape[:2], bool)
    first = None
    if confirm:
        again, again_error, again_record = read_exact(confirm, look, old_fill)
        for key in SAME:
            if again_record.get(key) != record.get(key):
                raise SystemExit(f"--confirm differs in {key}: {again_record.get(key)}, {record.get(key)} wanted")
        if again_record.get("seed") == record.get("seed"):
            raise SystemExit("--confirm was drawn with the same seed")
        drawn = np.isfinite(again).all(-1)
        if np.isfinite(exact).all():
            first = judged(exact, error, engine, record)[1]
        exact[drawn], error[drawn] = again[drawn], again_error[drawn]
    if not np.isfinite(exact).all():
        raise SystemExit(f"{exact_dir} holds pixels that were not drawn")

    proven, real = judged(exact, error, engine, record)
    d = engine - exact
    still_open = first & ~proven if first is not None else np.zeros_like(proven)
    lab = np.sqrt(((oklab(engine) - oklab(exact)) ** 2).sum(-1))
    is_flat = flat(exact)
    where, groups = places(d, real)
    unproven = float(1 - proven.mean())
    result = {
        "record": record, "engine": str(engine_png), "confirmed": int(drawn.sum()),
        "unproven": unproven, "verdict": unproven <= UNPROVEN_MOST and not still_open.any(), "step_error": step_error(record),
        "all": measures(d, lab, proven), "flat": measures(d, lab, proven & is_flat), "edges": measures(d, lab, proven & ~is_flat),
        "real": int(real.sum()), "real_share": float(real.mean()), "places": where, "groups": groups,
        "asked_again": int((real & drawn).sum()), "open": int(still_open.sum()),
        "open_largest": round(float(np.abs(d[still_open]).max()), 2) if still_open.any() else 0,
    }
    return result, exact, engine, d, proven, real


def picture(exact, engine, d, proven, scale=16):
    """Exact, engine, and their difference about mid grey, `scale` grey steps for a code; unproven pixels magenta."""
    diff = np.clip(128 + d * scale, 0, 255)
    diff[~proven] = (255, 0, 255)
    gap = np.zeros((exact.shape[0], 4, 3))
    row = np.concatenate([np.clip(exact + .5, 0, 255), gap, engine, gap, diff], axis=1)
    return row.astype(np.uint8)


def left_out(record):
    """What the exact picture leaves out, by name: its row says so, since what the engine draws of it counts as different."""
    names = record.get("left_out") or {}
    return [k for k, n in names.items() if n] if isinstance(names, dict) else list(names)


def table(results):
    lines = ["| Frame | Size | Error | Unproven | Mean R, G, B | RMS | 99.9% | Largest | Flat RMS | Edge RMS | OKLab 99.9% | Real | Of them asked again |",
             "|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    for name, r in results:
        rec, a = r["record"], r["all"]
        rms = lambda k: f"{r[k]['rms']:.2f}" if r[k] else "none"
        notes = [*(["light averaged over the pixel first"] if look_at(rec) == "pixel" else []), *([] if r["verdict"] else ["no verdict"]), *(f"without {k}" for k in left_out(rec))]
        name += f" ({', '.join(notes)})" if notes else ""
        if not a:
            lines.append(f"| {name} | {rec['width']}x{rec['height']} | {rec['tolerance']} | all | | | | | | | | | |")
            continue
        again = f"{r['asked_again']} of {r['real']}" if r["real"] else "none real"
        again += f", {r['open']} open, up to {r['open_largest']}" if r["open"] else ""
        lines.append(
            f"| {name} | {rec['width']}x{rec['height']} | {rec['tolerance']} | {r['unproven']:.2%} | "
            f"{', '.join(f'{m:+.2f}' for m in a['mean'])} | {a['rms']:.2f} | {a['p999']:.1f} | {a['max']:.1f} | {rms('flat')} | {rms('edges')} | "
            f"{a['oklab']['p999']:.4f} | {r['real_share']:.2%} | {again} |")
    return "\n".join(lines)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("paths", nargs="+", type=Path)
    p.add_argument("--table", action="store_true")
    p.add_argument("--confirm", type=Path)
    p.add_argument("--out", type=Path, help="writes NAME.json, NAME.png and redraw.u8 there")
    p.add_argument("--name")
    p.add_argument("--look-at", choices=("place", "pixel"), default="place", help="the engine's rule")
    p.add_argument("--old-fill", action="store_true", help="the engine is of before the 52nd: its automatic fill is worked out from the lamps, and a sky sends half on")
    a = p.parse_args()
    if a.table:
        print(table([(f.stem, json.loads(f.read_text())) for f in a.paths]))
        return 0
    if len(a.paths) != 2:
        p.error("EXACT_DIR and ENGINE.png")
    result, exact, engine, d, proven, real = compare(*a.paths, a.confirm, a.look_at, a.old_fill)
    name = a.name or f"{result['record'].get('scene', 'frame')}-{result['record']['frame']}"
    if a.out:
        a.out.mkdir(parents=True, exist_ok=True)
        (a.out / f"{name}.json").write_text(json.dumps(result, indent=1) + "\n")
        write_png(a.out / f"{name}.png", picture(exact, engine, d, proven))
        real.astype(np.uint8).tofile(a.out / "redraw.u8")
    print(table([(name, result)]))
    if result["record"].get("traced_curves"):
        print(f"  {result['record']['traced_curves']} traced curves are the evaluator's chords, up to {result['record'].get('traced_departure_pixels')} "
              "pixels from the curve, which no error above holds")
    if result["record"].get("step_change"):
        print(f"  half the step changes {result['record']['step_change']}, taken as an error of {result['step_error']:.3f}")
    for q in result["places"]:
        print(f"  {q['box']}: {q['pixels']} pixels, mean {q['mean']}, largest {q['max']} at {q['at']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
