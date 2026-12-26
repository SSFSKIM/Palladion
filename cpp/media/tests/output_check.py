"""C4's `output-check`: a finished video in each output (`palladion master --output-transform`) shows the colours that were
authored, and says what it is.

Flat patches of every colour of the SDK's palette and of 4,096 random ones, drawn in `Screen` and on a card in the world
(`PlanarInWorld`), are made into a video in sRGB, Rec.709, Display P3 and PQ, decoded by the pinned ffmpeg to its own
samples, and taken back to CIE XYZ here, by the standards' formulas and by nothing but the tags that the file states:

- each patch is within a CIEDE2000 of 1 of the authored colour, PQ's by its white of 203 cd/m2, or as near as the output's
  10 bits hold it: of all sRGB's colours one in 2,000, light and nearly grey, is up to 1.4 from the nearest codes of PQ.
  Where a colour lies in the middle between two codes, to within what sixteen-bit floats leave open (TIE), either will do.
  Of PQ's random colours one in a thousand may be further, up to 2 (STRAY);
- ffprobe reads each output's tags in the .mp4 and in its stream alone, and of PQ the mastering display and the light level;
- in the stream those two messages stand once in each key frame, and in no other picture;
- no chunk of one output is another's;
- light of a 3D scene, up to 64 times white, is in PQ what the look `film` makes of it by its page (docs/doperpowers/specs/2026-12-25-c4-film-look.md),
  and in sRGB too.

    python3 cpp/media/tests/output_check.py --out DIR [--size 1920x1080] [--random 4096]

At 3840x2160 NVENC encodes in cells. Runs a daemon of its own. Writes DIR/output-check.json. Exit 0 when everything holds.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from itertools import product
from pathlib import Path

import numpy as np
from chunk_check import Bench
from master_check import BIN, ROOT, out_of, tool

sys.path.insert(0, str(ROOT / "tests/reference"))
from film_look import A as TO_REC2020  # noqa: E402
from film_look import film2  # noqa: E402

ACROSS, DOWN = 20, 11  # patches on a page of 16:9, each 1/20 of the width; the last 1/45 of the height is background
SCENE = '''
import json
import math
from pathlib import Path

import palladion as P
from palladion import core

plan = json.loads(Path(__file__).with_name("plan.json").read_text())
s = P.Scene(fps=60)
side = 128 / 9 / {across}
steps = []
for k, page in enumerate(plan["pages"]):
    patches = [P.Square(side_length=side, fill_color=c, fill_opacity=1, stroke_width=0)
               .move_to(((i % {across} + 0.5) * side - 64 / 9, 4 - (i // {across} + 0.5) * side, 0)) for i, c in enumerate(page)]
    # A later page lies over the ones before it, on cards by a hair.
    held = P.InWorld(*patches).shift(0.001 * k * P.OUT) if plan["world"] else P.Group(*patches)
    steps.append(P.Sequential(P.Add(held), P.Wait(4 / 60)))
if plan["world"]:  # ten units before the cards, and as wide there as the frame
    camera = core.Camera(key="camera")
    camera.translation, camera.vertical_fov = (0.0, 0.0, 10.0), 2 * math.atan(0.4)
    s.add(P.Mobject(camera))
# Then something small moves in the ground below the patches, which NVENC encodes as one cell of the picture.
dot = P.Square(side_length=0.1, fill_color="#FFFFFF", fill_opacity=1, stroke_width=0).move_to((-3, -3.91, 0))
s.timeline = P.Sequential(*steps, P.Add(dot), dot.animate(run_time=0.5).shift(P.RIGHT * 6))
if __name__ == "__main__":
    P.run(s)
'''.format(across=ACROSS)
LIT = '''
import json
import math
from pathlib import Path

import palladion as P
from palladion import core

plan = json.loads(Path(__file__).with_name("plan.json").read_text())
s = P.Scene(fps=60, fill_light=0)
side = 8 / {across}
for i, light in enumerate(plan["light"]):  # black sheets that give light of their own, as wide as the frame at ten units
    x, y = (i % {across}) * side - 4, 2.25 - (i // {across}) * side
    sheet = core.Surface(positions=[(x, y - side, 0.0), (x + side, y - side, 0.0), (x + side, y, 0.0), (x, y, 0.0)], indices=[(0, 1, 2), (0, 2, 3)], key=f"sheet{{i}}")
    sheet.base_color, sheet.emission = (0.0, 0.0, 0.0), tuple(light)
    s.add(P.Mobject(sheet))
dark = core.Light(kind="directional", key="none")
dark.illuminance = 0.0
camera = core.Camera(key="camera")
camera.translation, camera.vertical_fov, camera.exposure = (0.0, 0.0, 10.0), 2 * math.atan(0.225), math.log2(1 / 1.2)
s.add(P.Mobject(dark), P.Mobject(camera))
s.camera.finish = None  # which a lit scene has by itself; the look alone is judged here
s.timeline = P.Wait(0.1)
if __name__ == "__main__":
    P.run(s)
'''.format(across=ACROSS)
# range, matrix, transfer, primaries, chroma's place, as ffprobe names them (H.273).
TAGS = {"sRGB": ("tv", "bt709", "iec61966-2-1", "bt709", "left"), "Rec.709": ("tv", "bt709", "bt709", "bt709", "left"),
        "Display P3": ("tv", "bt709", "iec61966-2-1", "smpte432", "left"), "PQ": ("tv", "bt2020nc", "smpte2084", "bt2020", "topleft")}
MASTERING = {"red_x": 0.68, "red_y": 0.32, "green_x": 0.265, "green_y": 0.69, "blue_x": 0.15, "blue_y": 0.06, "white_point_x": 0.3127,
             "white_point_y": 0.329, "min_luminance": 0.0001, "max_luminance": 1000.0}

# ---------------------------------------------------------------- what the samples show, by the standards alone
PRIMARIES = {"bt709": ((0.64, 0.33), (0.30, 0.60), (0.15, 0.06)), "smpte432": ((0.68, 0.32), (0.265, 0.69), (0.15, 0.06)),
             "bt2020": ((0.708, 0.292), (0.17, 0.797), (0.131, 0.046))}
D65 = np.array([0.3127 / 0.3290, 1.0, (1 - 0.3127 - 0.3290) / 0.3290])


def to_xyz(primaries: str) -> np.ndarray:
    m = np.array([(x, y, 1 - x - y) for x, y in PRIMARIES[primaries]]).T
    return m * np.linalg.solve(m, D65)


def srgb_light(v: np.ndarray) -> np.ndarray:
    return np.where(v <= 0.04045, v / 12.92, ((np.maximum(v, 0) + 0.055) / 1.055) ** 2.4)


def pq_light(v: np.ndarray) -> np.ndarray:
    """ST 2084, over graphics white."""
    e = np.maximum(v, 0) ** (32 / 2523)
    return 10000 / 203 * (np.maximum(e - 3424 / 4096, 0) / (2413 / 128 - 2392 / 128 * e)) ** (16384 / 2610)


LIGHT = {"iec61966-2-1": srgb_light, "bt709": lambda v: np.maximum(v, 0) ** 2.4, "smpte2084": pq_light}  # BT.1886 for BT.709's
WEIGHTS = {"bt709": (0.2126, 0.0722), "bt2020nc": (0.2627, 0.0593)}


def shown(ycc: np.ndarray, tags: dict[str, str]) -> np.ndarray:
    """The XYZ of limited-range 10-bit codes by a stream's tags, white at 1."""
    assert tags["color_range"] == "tv"
    y, cb, cr = (ycc[:, 0] - 64) / 876, (ycc[:, 1] - 512) / 896, (ycc[:, 2] - 512) / 896
    kr, kb = WEIGHTS[tags["color_space"]]
    r, b = y + 2 * (1 - kr) * cr, y + 2 * (1 - kb) * cb
    rgb = np.stack([r, (y - kr * r - kb * b) / (1 - kr - kb), b], 1)
    return LIGHT[tags["color_transfer"]](rgb) @ to_xyz(tags["color_primaries"]).T


TIE = 0.03  # of a code: the rounding of a card's colour, kept in halves or as finely, moves a sample of PQ by up to about 0.02


def nearest(xyz: np.ndarray, tags: dict[str, str], lean: tuple[float, float, float] = (0, 0, 0)) -> np.ndarray:
    """The codes nearest to it, by the same tags; `lean` is added to the three before they are rounded."""
    light = np.maximum(xyz @ np.linalg.inv(to_xyz(tags["color_primaries"])).T, 0)
    p = (light * 203 / 10000) ** (2610 / 16384)
    v = {"iec61966-2-1": lambda: np.where(light <= 0.0031308, light * 12.92, 1.055 * light ** (1 / 2.4) - 0.055), "bt709": lambda: light ** (1 / 2.4),
         "smpte2084": lambda: ((3424 / 4096 + 2413 / 128 * p) / (1 + 2392 / 128 * p)) ** (2523 / 32)}[tags["color_transfer"]]()
    kr, kb = WEIGHTS[tags["color_space"]]
    y = v @ (kr, 1 - kr - kb, kb)
    return np.round(np.stack([64 + 876 * y, 512 + 896 * (v[:, 2] - y) / 2 / (1 - kb), 512 + 896 * (v[:, 0] - y) / 2 / (1 - kr)], 1) + lean)


def lab(xyz: np.ndarray) -> np.ndarray:
    t = xyz / D65
    f = np.where(t > (6 / 29) ** 3, np.cbrt(t), t * (29 / 6) ** 2 / 3 + 4 / 29)
    return np.stack([116 * f[:, 1] - 16, 500 * (f[:, 0] - f[:, 1]), 200 * (f[:, 1] - f[:, 2])], 1)


def ciede2000(p: np.ndarray, q: np.ndarray) -> np.ndarray:
    """Sharma, Wu and Dalal's form (2005)."""
    c = (np.hypot(p[:, 1], p[:, 2]) + np.hypot(q[:, 1], q[:, 2])) / 2
    g = 0.5 * (1 - np.sqrt(c**7 / (c**7 + 25.0**7)))
    a1, a2 = (1 + g) * p[:, 1], (1 + g) * q[:, 1]
    c1, c2 = np.hypot(a1, p[:, 2]), np.hypot(a2, q[:, 2])
    h1, h2 = np.degrees(np.arctan2(p[:, 2], a1)) % 360, np.degrees(np.arctan2(q[:, 2], a2)) % 360
    grey = c1 * c2 == 0
    dh = np.where(grey, 0, (h2 - h1 + 180) % 360 - 180)
    dl, dc, dH = q[:, 0] - p[:, 0], c2 - c1, 2 * np.sqrt(c1 * c2) * np.sin(np.radians(dh / 2))
    l, c = (p[:, 0] + q[:, 0]) / 2, (c1 + c2) / 2
    h = np.where(grey, h1 + h2, np.where(abs(h1 - h2) <= 180, (h1 + h2) / 2, (h1 + h2 + 360) / 2 % 360))
    t = (1 - 0.17 * np.cos(np.radians(h - 30)) + 0.24 * np.cos(np.radians(2 * h)) + 0.32 * np.cos(np.radians(3 * h + 6))
         - 0.20 * np.cos(np.radians(4 * h - 63)))
    sl, sc, sh = 1 + 0.015 * (l - 50) ** 2 / np.sqrt(20 + (l - 50) ** 2), 1 + 0.045 * c, 1 + 0.015 * c * t
    rt = -2 * np.sqrt(c**7 / (c**7 + 25.0**7)) * np.sin(np.radians(60 * np.exp(-(((h - 275) / 25) ** 2))))
    return np.sqrt((dl / sl) ** 2 + (dc / sc) ** 2 + (dH / sh) ** 2 + rt * dc / sc * dH / sh)


# Three pairs of the paper's table, one of them across the turn of the hue.
SHARMA = (((50, 2.6772, -79.7751), (50, 0, -82.7485), 2.0425), ((50, 2.5, 0), (50, 0, -2.5), 4.3065),
          ((22.7233, 20.0904, -46.6940), (23.0331, 14.9730, -42.5619), 2.0373))


# ---------------------------------------------------------------- the file
def told(file: Path) -> tuple[dict[str, str], dict[str, float]]:
    """ffprobe's tags of a video's stream, and the numbers of its display's messages, from the container or its first picture."""
    entries = "stream=color_range,color_space,color_transfer,color_primaries,chroma_location"
    s = json.loads(out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", entries, "-of", "json", file]).stdout)["streams"][0]
    of_stream = json.loads(out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_streams", "-of", "json", file]).stdout)["streams"][0]
    f = json.loads(out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-read_intervals", "%+#1", "-show_frames", "-of", "json", file]).stdout)["frames"][0]
    numbers: dict[str, float] = {}
    for data in [*(of_stream.get("side_data_list", []) if file.suffix == ".mp4" else f.get("side_data_list", []))]:
        if "aster" in data["side_data_type"] or "light" in data["side_data_type"]:
            for k, v in data.items():
                if k != "side_data_type":
                    n, _, d = str(v).partition("/")
                    numbers[k] = float(n) / float(d or 1)
    return s, numbers


def pictures(stream: bytes) -> list[tuple[bool, int, int]]:
    """Of each picture of an HEVC stream in Annex B: whether it is a key frame, its prefix SEI units and its slices."""
    out: list[tuple[bool, int, int]] = []
    before = 0
    for m in re.finditer(b"\0\0\1", stream):
        kind = stream[m.end()] >> 1 & 63
        before += kind == 39
        if kind < 32:
            if stream[m.end() + 2] >> 7:
                out.append((16 <= kind <= 23, before, 0))
                before = 0
            out[-1] = (*out[-1][:2], out[-1][2] + 1)
    return out


# PQ's codes are so coarse for an eye that a patch coded one or two off is past 1. That is the encoder's scatter and no wrong
# conversion: an L40S at 1080p had these many colours past 1 of 4,160 at five settings (luma's quantiser/chroma's), other
# colours at each, at a mean of 0.19 to 0.21: 14/11 one (1.463), 14/8 one, 15/9 two, 15/9 with key frames 9 finer three, 16/10
# with key frames 9 finer 22 (3.0). Nobody sees 1.5 on a single colour, so one of the random ones in a thousand may be past 1,
# up to 2, and none of the palette's. A wrong matrix, range or transfer moves many colours, the palette's too, and is still
# caught. Don't tighten this for one colour, nor loosen it for more: that many are a quantiser too coarse
# (docs/doperpowers/plans/2026-12-24-c12-n4-encoder-quality.md, "PQ").
STRAY = 1000


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--size", default="1920x1080")
    ap.add_argument("--random", type=int, default=4096)
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    width, height = map(int, a.size.split("x"))
    scratch = Path(tempfile.mkdtemp(prefix="pld-output-"))
    runtime = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache"),
           "PALLADION_DAEMON": str(BIN / "palladiond"), "PALLADION_FRAME_PATH": "loop"}
    b = Bench(scratch, env, "master-1080p", a.size)
    failed: list[str] = []
    measured: dict = {}

    def hold(ok: bool, what: str) -> None:
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failed.append(what)

    for p, q, want in SHARMA:
        assert abs(ciede2000(np.array([p], float), np.array([q], float))[0] - want) < 1e-4
    sys.path.insert(0, str(ROOT / "python"))
    from palladion.theme import colors

    palette = sorted({"#%02X%02X%02X" % tuple(round(x * 255) for x in c) for c in vars(colors).values() if isinstance(c, colors.ManimColor)})
    rng = np.random.default_rng(20261223)
    codes = [*palette, *("#%02X%02X%02X" % tuple(c) for c in rng.integers(0, 256, (a.random, 3)))]
    per = ACROSS * DOWN
    pages = [codes[k:k + per] for k in range(0, len(codes), per)]
    authored = np.array([[int(c[i:i + 2], 16) for i in (1, 3, 5)] for c in codes]) / 255
    light = srgb_light(authored) @ to_xyz("bt709").T
    want = lab(light)
    side = width / ACROSS

    def patches(video: Path, pages: list = pages) -> np.ndarray:
        """The mean Y'CbCr of the middle quarter of each patch, in the page's last picture."""
        assert out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=pix_fmt", "-of", "csv=p=0",
                       video]).stdout.split() == [b"yuv420p10le"]
        raw = np.frombuffer(out_of([tool("ffmpeg"), "-v", "error", "-i", video, "-map", "0:v:0", "-fps_mode", "passthrough", "-f", "rawvideo",
                                    "-pix_fmt", "yuv420p10le", "-"]).stdout, "<u2").reshape(-1, height * width * 3 // 2)
        out = []
        for k, page in enumerate(pages):
            f = raw[4 * k + 3]
            y = f[:height * width].reshape(height, width)
            c = f[height * width:].reshape(2, height // 2, width // 2)
            for i in range(len(page)):
                x0, y0 = (i % ACROSS + 0.375) * side, (i // ACROSS + 0.375) * side
                box = lambda s: (slice(round(y0 / s), round((y0 + side / 4) / s)), slice(round(x0 / s), round((x0 + side / 4) / s)))  # noqa: E731
                out.append((y[box(1)].mean(), c[0][box(2)].mean(), c[1][box(2)].mean()))
        return np.array(out)

    keys: dict[str, set[str]] = {}
    try:
        for world in (False, True):
            scene = scratch / ("world" if world else "screen")
            scene.mkdir()
            (scene / "scene.py").write_text(SCENE)
            (scene / "plan.json").write_text(json.dumps({"pages": pages, "world": world}))
            package = b.build(scene)
            for output, tags in TAGS.items():
                what = f"{output}, {'PlanarInWorld' if world else 'Screen'}"
                video = scratch / f"{scene.name}-{output.replace(' ', '')}.mp4"
                result, listing, _ = b.master(package, video, "--output-transform", output)
                hold(result["encode"]["bits"] == 10 and result["encode"]["renderer"] == "loop", f"{what}: 10 bits by the frame loop")
                stated, display = told(video)
                stream = video.with_suffix(".hevc")
                # Its filter by name: ffmpeg takes a first slice of 256 to 511 bytes, whose length begins 00 00 01, for Annex B
                # and copies the .mp4's units as they are.
                out_of([tool("ffmpeg"), "-v", "error", "-y", "-i", video, "-map", "0:v:0", "-c", "copy", "-bsf:v", "hevc_mp4toannexb",
                        "-f", "hevc", stream])
                for file in (video, stream):
                    s, d = told(file)
                    got = tuple(s.get(k, "") for k in ("color_range", "color_space", "color_transfer", "color_primaries", "chroma_location"))
                    hold(got == tags, f"{what}: the {file.suffix} states {', '.join(got)}")
                    asked = {**MASTERING, "max_content": 0, "max_average": 0} if output == "PQ" else {}
                    hold(d.keys() == asked.keys() and all(abs(d[k] - v) < 1e-9 for k, v in asked.items()),
                         f"{what}: the {file.suffix} {'names its display: ' + json.dumps(d) if d else 'names no display'}")
                units = pictures(stream.read_bytes())
                hold(all(n == (key and output == "PQ") for key, n, _ in units) and any(key for key, _, _ in units),
                     f"{what}: messages in {sum(n for _, n, _ in units)} units over {sum(key for key, _, _ in units)} key frames, up to "
                     f"{max(s for _, _, s in units)} slices a picture")
                if sys.platform == "linux" and height == 2160:
                    hold({1} < {s for _, _, s in units}, f"{what}: whole pictures and pictures of cells")
                far = ciede2000(want, lab(shown(patches(video), stated)))
                worst = int(far.argmax())
                best = ciede2000(want, lab(shown(nearest(light, stated), stated)))
                either = np.max([ciede2000(want, lab(shown(nearest(light, stated, lean), stated))) for lean in product((-TIE, TIE), repeat=3)], 0)
                measured[what] = {"bytes": result["encode"]["bitstream_bytes"], "past_99_of_100": float(np.percentile(far, 99)),
                                  "most": float(far.max()), "mean": float(far.mean()), "palette_most": float(far[:len(palette)].max()),
                                  "at": codes[worst], "past_1": int((far >= 1).sum()), "nearest_codes_most": float(best.max())}
                over = far >= np.maximum(1, either + 0.01)
                few = len(codes) // STRAY if output == "PQ" else 0
                hold(over.sum() <= few and (far < 2).all() and not over[:len(palette)].any(),
                     f"{what}: {len(codes)} colours, {len(palette)} the palette's, are within {far.max():.3f} of the authored one (CIEDE2000; "
                     f"{far.mean():.3f} on average, {far[:len(palette)].max():.3f} at most of the palette's), the farthest {codes[worst]}; the nearest codes are "
                     f"within {best.max():.3f}, and {(far >= 1).sum()} colours are past 1")
                keys.setdefault(output, set()).update(c["key"] for c in listing["chunks"])
        hold(len(set.union(*keys.values())) == sum(map(len, keys.values())), "no chunk of one output is another's")
        lit = scratch / "lit"
        lit.mkdir()
        (lit / "scene.py").write_text(LIT)
        hues = np.concatenate([[(1, 1, 1), (1, 0, 0), (0, 1, 0), (0, 0, 1), (1, 0.6, 0.35)], rng.random((per // 11 - 5, 3)) ** 2])
        given = np.concatenate([hues / hues.max(1, keepdims=True) * 2.0**k for k in np.linspace(-5, 6, 11)])
        (lit / "plan.json").write_text(json.dumps({"light": given.tolist()}))
        package = b.build(lit)
        for output, peak, p3 in (("PQ", 1000 / 203, True), ("sRGB", 1.0, False)):
            video = scratch / f"lit-{output}.mp4"
            result, _, _ = b.master(package, video, "--output-transform", output)
            hold(result["encode"]["renderer"] == "loop", f"{output}, 3D light: by the frame loop")
            stated, _ = told(video)
            must = np.array([film2(np.array(TO_REC2020) @ c, peak, p3) for c in given]) @ to_xyz("bt709").T
            far = ciede2000(lab(must), lab(shown(patches(video, [given]), stated)))
            best = ciede2000(lab(must), lab(shown(nearest(must, stated), stated)))
            worst = int(far.argmax())
            measured[f"{output}, 3D light"] = {"most": float(far.max()), "mean": float(far.mean()), "at": given[worst].tolist(), "nearest_codes_most": float(best.max())}
            hold((far < np.maximum(1, best + 0.3)).all(), f"{output}, 3D light: {len(given)} colours are within {far.max():.3f} of what the look film shows (CIEDE2000; "
                 f"{far.mean():.3f} on average), the farthest {given[worst].round(4).tolist()}; the nearest codes are within {best.max():.3f}")
    finally:
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(runtime, ignore_errors=True)
        (a.out / "output-check.json").write_text(json.dumps({"failed": failed, "size": a.size, "measured": measured}, indent=1) + "\n")
        if failed:
            print(f"left in {scratch}")
        else:
            shutil.rmtree(scratch, ignore_errors=True)
    print(f"{len(failed)} failed" if failed else "all hold")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
