"""C12's `loop-check`: `palladion master` and the picture commands drawn by the frame loop (PALLADION_FRAME_PATH=loop), on a package of shapes, one of meshes, one of both, and two
with a surface given as a formula, which the `master` presets draw with code of each package's own.

- the lossless video's frames are the bytes the loop's own program draws (pld-source-runs); a second request in a row,
  its chunks thrown away, gives them again from the same daemon;
- a row of frames of one key is drawn once, over a cut between two chunks too where one stream holds both (hardware), also
  in a scene that reads the clock, where only the keys can tell;
- `render`, `frame` and `sheet` show the video's frames, at any size, each row drawn once and an equal frame anywhere in
  `render` a name of its first file, each cell of a sheet the frame its list says; `keys` gives the keys the video's listing has;
- where the device has an encoder, the finished video shows those frames, each its own; where it has none, refused by name;
- there too, `--bits 10` finishes a video of 10-bit samples that shows the same frames, with chunks of its own; a finished
  preset has them unasked, and of 8 bits where the encoder's surfaces have no room for 10;
- the same packages with the loop's other 2D function (PALLADION_2D=tier0), from the same daemon: `frame` draws its
  video's frames too, under keys of their own, and neither function takes a chunk of the other's;
- requests for several packages in turn, twice, from the daemon that drew all the others: a new daemon's bytes;
- a 4K video mixes cells and whole pictures (NVENC), each close to the lossless one, and its last chunk made
  again by itself has the same bytes; a light changing in place stays in cells throughout;
- a job the loop does not have yet, and a renderer or a 2D function nobody knows: refused by name;
- the next daemon finds the last one's pipelines, of another project too and though that one was killed; one whose file was
  cut short it makes again;
- a frame whose meshes the device has no room for ends its request by their name, and the daemon draws the next one;
- its daemon ends when it is told to, or is idle, with an encoder open;
- --cache-write says that nothing was stored;
- motion blur: the frames of the loop's own program at the steps and the angle that are drawn, from two views of a frame
  where an angle is asked for (no Mac's), other chunks for another shutter and the same for the same one however it was asked
  for, and the picture of no blur wherever nothing moves;
- where frames took a picture for each step of the shutter, one line for each reason says which and what asks for them, of kept chunks too;
- in a finished video of which nothing is said, the frames with 3D have the motion blur of 180 degrees and those of shapes
  alone have none, in one job for a film of both; where such a frame is made of separate pictures and has no room, the video is
  the sharp one whole and says why, and one whose blur was asked for is refused;
- beside it the daemon of the present renderer (PALLADION_FRAME_PATH=present), from the same binaries and in the same
  directory: its own process, and neither takes a chunk of the other's (`--alone` leaves out this and the next, on a host
  where that renderer has no device);
- with neither variable set, in that same daemon: the loop draws, beside the present renderer's
  other commands. What it refuses (a preset, a frame that never fits its memory) the present renderer draws whole, and
  the reply, standard error and the daemon's log say so; what fails still fails.

    python3 cpp/media/tests/loop_check.py --out DIR [--size 640x360] [--alone]

The CPU's Vulkan driver is taken with PALLADION_GPU_ADAPTER=llvmpipe and VK_DRIVER_FILES. Runs daemons of its own.
Writes DIR/loop-check.json. Exit 0 when everything holds.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np
from chunk_check import Bench, frame_md5
from film_check import package_hash
from master_check import BIN, ROOT, out_of, tool

SHARP = ("--shutter-steps", "1")  # a finished preset alone has motion blur where nothing is said

SOLID = '''
import numpy as np
import palladion as P
from palladion import core
from palladion import expr as X

s = P.Scene(fps=60)
corners = np.array([(x, y, z) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)], float)
faces = [(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1), (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4),
         (1, 5, 7), (1, 7, 3)]
box = core.Surface(positions=corners, indices=faces, key="box")
box.base_color = (0.2, 0.5, 0.9)
slab = core.Surface(positions=corners * (3, 3, 0.1) - (0, 0, 1.6), indices=faces, key="slab")
slab.base_color = (0.7, 0.7, 0.65)
camera = core.Camera(key="camera")
camera.translation = (0.0, -9.0, 3.0)
camera.rotation = (0.5984, 0.0, 0.0, 0.8012)
sun = core.Light(kind="directional", key="sun", casts_shadows=False)  # which the CPU's driver and the present renderer have not
sun.rotation = (0.35, 0.2, 0.0, 0.915)
sun.illuminance = 5.0
sky = core.Light(kind="environment", key="sky")
sky.color, sky.illuminance = (0.6, 0.7, 0.85), 0.4
moving = P.Mobject(box)
s.add(moving, *(P.Mobject(n) for n in (slab, camera, sun, sky)))
solid = P.Sequential(moving.animate(run_time=1.5).shift(P.RIGHT * 2), P.Wait(1.0))
s.timeline = solid
'''
BOTH = '''
title = P.Text("a box, moved", font_size=40, key="title")
title.shift(P.UP * 3)
s.timeline = P.Parallel(solid, P.Sequential(P.Wait(0.5), P.FadeIn(title, run_time=0.5)))
'''
# The same without what the frame loop alone draws, where the present renderer takes over nothing: a finish, which every lit
# scene has, and light from all round, which is darker where things stand in its way (frame_keys.h, lamp_that_casts).
SUNLIT = SOLID.replace("(slab, camera, sun, sky)", "(slab, camera, sun)") + "s.camera.finish = None\n" + BOTH
# Still but for frame 270, and it reads the clock at every frame. The two waits meet at frame 180: a cut inside the first row.
# Without a finish, whose grain is another at every frame.
CLOCK = '''
s.camera.finish = None
s.add(P.Mobject(core.Surface(positions=corners - (0, 0, 3), indices=faces, key="stepping"))
      .shift([X.where(X.time() >= 4.5, 1.0, -1.0), 0, 0]))
s.timeline = P.Sequential(P.Wait(3.0), P.Wait(3.0))
'''
# Its box has no place for a moment between two frames: where the shutter opens it can be drawn, and not at the shutter's second step.
DIPS = '''
s.add(P.Mobject(core.Surface(positions=corners - (0, 0, 3), indices=faces, key="dips"))
      .shift([X.sqrt(X.where(X.abs(X.time() - 30.1 / 60) < .05 / 60, -1.0, 1.0)), 0, 0]))
'''
CURVED = '''
def ripple(u, v):
    return u, v, 0.4 * X.cos(3 * u - 2 * X.time()) + 0.3 * v * X.cos(v)

s.add(P.ParametricSurface(ripple, u_range=(-3, 3), v_range=(-2, 2), resolution=(48, 32), color=P.BLUE, key="wave"))
'''
BOWL = '''
s.add(P.ParametricSurface(lambda u, v: (u, v, 0.1 * (u * u + v * v) - 1), u_range=(-3, 3), v_range=(-2, 2),
                          resolution=(48, 32), color=P.GREEN, key="bowl"))
'''
LOOK = '''
import palladion.shader;
struct Ink : IFrameEffect {
    struct Params { [Range(0, 1)] float amount; [Color] float3 to; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(lerp(c.xyz, p.to, p.amount), c.w); }
};
'''
PULSE = """
import palladion as P

s = P.Scene(fps=60)
lamp = P.Circle(.6, fill_color="#ffe090", fill_opacity=1, stroke_width=0).set_opacity(.1)
s.timeline = P.Sequential(P.Add(lamp), lamp.animate(run_time=.5, rate_func=P.linear).set_opacity(1))
"""
INKED = '''
import palladion as P

s = P.Scene(fps=60)
dot = P.Circle(radius=1, color="#e0a030")
s.add(dot)
s.camera.add_effects(P.ShaderEffect("look.slang", "Ink", amount=.4, to="#30a060"))
s.play(dot.animate.shift(P.RIGHT * 3), run_time=1)
'''
RUN = '''
if __name__ == "__main__":
    P.run(s)
'''


def slices(stream: bytes) -> list[int]:
    """How many slices each picture of an HEVC stream in Annex B has."""
    out: list[int] = []
    for m in re.finditer(b"\0\0\1", stream):
        if stream[m.end()] >> 1 & 63 < 32:  # a picture's; its third byte opens with first_slice_segment_in_pic_flag
            if stream[m.end() + 2] >> 7:
                out.append(0)
            out[-1] += 1
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--size", default="640x360")
    ap.add_argument("--alone", action="store_true")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    width, height = map(int, a.size.split("x"))
    scratch = Path(tempfile.mkdtemp(prefix="pld-loop-"))
    runtime = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache"),
           "PALLADION_DAEMON": str(BIN / "palladiond"), "PALLADION_FRAME_PATH": "loop"}
    env.pop("PALLADION_2D", None)
    unset = {k: v for k, v in env.items() if k != "PALLADION_FRAME_PATH"}
    present = {**unset, "PALLADION_FRAME_PATH": "present"}
    b = Bench(scratch, env, "preview", a.size)
    failed: list[str] = []
    its_own: list[dict] = []
    measured: dict = {}

    def hold(ok: bool, what: str) -> None:
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failed.append(what)

    def run(*args, env=env) -> subprocess.CompletedProcess:
        return subprocess.run([str(BIN / "palladion"), *map(str, args)], env=env, capture_output=True, text=True)

    def stop(*envs: dict) -> None:
        """Ends the daemons of these environments, the frame loop's own too, all at once: a queue that stops this gives it 5 s."""
        for p in [subprocess.Popen([BIN / "palladion", "daemon", "stop"], env=its, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                  for e in envs for its in (e, {**e, "PALLADION_FRAME_PATH": "loop"})]:
            p.wait()

    def pid(env) -> int:
        return int(re.search(r"palladiond pid (\d+)", run("daemon", "status", env=env).stdout)[1])

    def daemon(name: str, **more) -> tuple[dict, subprocess.Popen, Path]:
        """A loop's daemon as this process's own child, so that how it ends is seen: its environment, it, its log."""
        at, log = runtime / name, scratch / f"{name}.log"
        at.mkdir(mode=0o700)
        socket = at / f"palladiond-loop-{out_of([BIN / 'palladiond', '--print-build-id']).stdout.decode()[:32]}.sock"
        its = {**env, "PALLADION_RUNTIME_DIR": str(at), **more}
        its_own.append(its)
        with log.open("w") as f:
            p = subprocess.Popen([str(BIN / "palladiond"), "--socket", str(socket)], env=its, stdout=f, stderr=f)
        while p.poll() is None and not socket.exists():
            time.sleep(0.02)
        return its, p, log

    def ends(p: subprocess.Popen, limit: float = 15) -> str:
        """Empty where the daemon ends by itself and in order."""
        try:
            return "" if p.wait(limit) == 0 else f"exit {p.returncode}"
        except subprocess.TimeoutExpired:
            p.kill()
            return f"still there after {limit} s"

    def pixels(video: Path, width: int = width, height: int = height) -> np.ndarray:
        data = out_of([tool("ffmpeg"), "-v", "error", "-i", video, "-map", "0:v:0", "-f", "rawvideo", "-pix_fmt", "rgba",
                       "-"]).stdout
        return np.frombuffer(data, np.uint8).reshape(-1, height, width, 4)

    def picture(file: Path) -> np.ndarray:
        size = out_of([tool("ffprobe"), "-v", "error", "-show_entries", "stream=width,height", "-of", "csv=p=0", file]).stdout
        w, h = map(int, size.split(b","))
        data = out_of([tool("ffmpeg"), "-v", "error", "-i", file, "-f", "rawvideo", "-pix_fmt", "rgba", "-"]).stdout
        return np.frombuffer(data, np.uint8).reshape(h, w, 4)

    def cell_of(sheet: np.ndarray, k: int, columns: int = 4, gap: int = 4) -> np.ndarray:
        cw, ch = (sheet.shape[1] - gap * (columns + 1)) // columns, (sheet.shape[0] - gap * 4) // 3
        y, x = gap + k // columns * (ch + gap), gap + k % columns * (cw + gap)
        return sheet[y:y + ch, x:x + cw]

    def filtered(p: np.ndarray, high: int, wide: int) -> np.ndarray:
        """A picture as a sheet's cell has it (box_filter.h): each pixel the rounded mean of the whole pixels it stands for."""
        v = p[..., :3].astype(np.int64)
        for axis, n in ((0, high), (1, wide)):
            first = np.arange(n) * p.shape[axis] // n
            many = np.maximum(first + 1, np.arange(1, n + 1) * p.shape[axis] // n) - first
            sums = np.concatenate([np.zeros_like(v.take([0], axis)), v.cumsum(axis)], axis)
            v = sums.take(first + many, axis) - sums.take(first, axis)
            count = many if axis == 0 else np.multiply.outer(count, many)[..., None]
        return ((v + count // 2) // count).astype(np.uint8)

    def unlike(a: np.ndarray, b: np.ndarray) -> str:
        """Empty for the same pictures of two jobs, or which are not, and by how much."""
        if a.shape != b.shape:
            return f": {a.shape} and {b.shape}"
        if np.array_equal(a, b):
            return ""
        a, b = (v.reshape(-1, *v.shape[-3:]) for v in (a, b))
        where, said = [k for k in range(len(a)) if not np.array_equal(a[k], b[k])], []
        for k in where:
            by = np.abs(a[k].astype(np.int16) - b[k]).max(-1)
            y, x = np.unravel_index(int(by.argmax()), by.shape)
            said.append(f"number {k} in {(by > 0).sum()} pixels, by {by.max()} at {x}, {y}")
        return f": {len(where)} of {len(a)} frames differ: " + "; ".join(said[:3])

    def rows(listing: dict, chunks: list[dict]) -> list[int]:
        """Where rows of frames of one key begin, a new one at the start of each of `chunks`."""
        starts, keys = {c["first"] for c in chunks}, [f["render_key"] for f in listing["frames"]]
        return [k for k in range(len(keys)) if k in starts or keys[k] != keys[k - 1]]

    def scene(name: str, text: str, **files: str) -> Path:
        (scratch / name).mkdir()
        for file, its in files.items():
            (scratch / name / file).write_text(its)
        (scratch / name / "scene.py").write_text(text)
        return b.build(scratch / name)

    for s in (signal.SIGTERM, signal.SIGHUP):  # stopped from outside, as by a queue at its limit: its daemons end too
        signal.signal(s, lambda n, _: sys.exit(128 + n))
    try:
        packages = {"shapes": b.beats("shapes", [(1, 200), (2, 180), (3, 60)]), "meshes": scene("meshes", SOLID + RUN),
                    "both": scene("both", SOLID + BOTH + RUN), "clock": scene("clock", SOLID + CLOCK + RUN),
                    "curved": scene("curved", SOLID + CURVED + RUN), "bowl": scene("bowl", SOLID + BOWL + RUN)}
        lengths = {"shapes": 440, "meshes": 150, "both": 150, "clock": 360, "curved": 150, "bowl": 150}
        drawn: dict[str, np.ndarray] = {}
        encoder = None
        for name, package in packages.items():
            count, lossless = lengths[name], scratch / f"{name}.mkv"
            result, listing, _ = b.master(package, lossless, "--sink", "readback")
            drawn[name] = pixels(lossless)
            oracle = scratch / f"{name}.rgba"
            out_of([ROOT / "build/release/bin/pld-source-runs", package, width, height, 1, 0, count, oracle],
                   env={**env, "PALLADION_GPU_ADAPTER": result["encode"]["device"].split(" ", 1)[1]})
            wrong = unlike(drawn[name], np.fromfile(oracle, np.uint8).reshape(-1, height, width, 4))
            hold(len(listing["frames"]) == count and (name != "shapes" or len(listing["chunks"]) > 1) and not wrong and len(np.unique(drawn[name][-1].reshape(-1, 4), axis=0)) > 2,
                 f"{name}: {result['encode']['rendered']} frames drawn for {count} in {len(listing['chunks'])} chunks: "
                 f"the bytes of the loop's own program ({result['encode']['seconds']:.2f} s){wrong}")
            measured[name] = result["encode"]
            begun = rows(listing, listing["chunks"])
            # The clock's box leaps once, at frame 270; frames share their mirrored rays with those up to three away (kRecordOffsets).
            hold(result["encode"]["rendered"] == len(begun) and
                 (name != "clock" or (len(listing["chunks"]) == 2 and 270 in begun and all(k in (0, 180) or 267 <= k <= 273 for k in begun))),
                 f"{name}: one frame drawn for each row of one key in a chunk")
            before = pid(env)
            shutil.rmtree(b.store())
            again, _, _ = b.master(package, lossless, "--sink", "readback")
            wrong = unlike(pixels(lossless), drawn[name])
            hold(again["encode"]["kept"] == 0 and pid(env) == before and not wrong,
                 f"{name}: asked for again, the same frames from the same daemon ({again['encode']['seconds']:.2f} s){wrong}")

            finished = scratch / f"{name}.mp4"
            p = run("master", package, "--size", a.size, "--out", finished, "--json")
            encoder = p.returncode == 0
            if not encoder:
                hold(("no hardware sink on this device" in p.stderr or "no hardware encoder on this platform" in p.stderr) and
                     not finished.exists(),
                     f"{name}: no finished video: {p.stderr.strip().splitlines()[-1][:200]}")
                continue
            shown = pixels(finished).astype(np.float32)[..., :3] @ np.array([.2126, .7152, .0722], np.float32)
            source = drawn[name].astype(np.float32)[..., :3] @ np.array([.2126, .7152, .0722], np.float32)
            error = [float(np.sqrt(np.mean((x - y) ** 2))) for x, y in zip(shown, source, strict=False)]
            moved = sum(error[i] > 1.05 * min(np.sqrt(np.mean((shown[i] - source[k]) ** 2))
                                              for k in range(max(0, i - 3), min(count, i + 4))) for i in range(len(error)))
            hold(len(shown) == count and max(error) < 6 and moved <= count // 50,
                 f"{name}: the finished video shows its {len(shown)} frames: rms at most {max(error):.2f}, {moved} nearer a "
                 "neighbour's")
            measured[f"{name} finished"] = encode = json.loads(p.stdout)["encode"]
            listing = json.loads(Path(f"{finished}.json").read_text())
            hold(encode["jobs"] == 1 and encode["rendered"] == len(rows(listing, listing["chunks"])),
                 f"{name}: {encode['rendered']} drawn for the finished video in one job: one for each row of one key in a chunk")

            deep = scratch / f"{name}-ten.mp4"
            p = run("master", package, "--size", a.size, "--out", deep, "--json", "--bits", "10")
            if p.returncode:
                hold(False, f"{name}: no video of 10-bit samples: {p.stderr.strip().splitlines()[-1][:200]}")
                continue
            ten = json.loads(p.stdout)["encode"]
            kind = out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=profile,pix_fmt",
                           "-of", "csv=p=0", deep]).stdout.decode().strip()
            theirs = {c["key"] for c in listing["chunks"]}
            keys = {c["key"] for c in json.loads(Path(f"{deep}.json").read_text())["chunks"]}
            far = float(np.sqrt(np.mean((pixels(deep).astype(np.float32) - drawn[name].astype(np.float32)) ** 2)))
            back = json.loads(run("master", package, "--size", a.size, "--out", finished, "--json").stdout)["encode"]
            hold(kind == "Main 10,yuv420p10le" and ten["bits"] == 10 and ten["kept"] == 0 and not theirs & keys and far < 6 and
                 back["kept"] == count, f"{name}: with --bits 10 a {kind} video, {far:.2f} rms from the frames, beside the "
                 "other's chunks in one store")

        p = run("master", packages["shapes"], "--size", "320x180", "--sink", "readback", "--cache-write", "--out",
                scratch / "cached.mkv", "--json")
        hold(p.returncode == 0 and "FRAME_CACHE_UNUSED" in p.stdout, "--cache-write says that nothing is stored")
        for name in ("curved", "bowl", "meshes"):  # one evaluator's vertices or the other's: a difference no eye finds
            master = scratch / f"{name}-master.mkv"
            result, _, _ = Bench(scratch, env, "master-1080p", a.size).master(packages[name], master, *SHARP, "--sink", "readback")
            by = np.abs(pixels(master).astype(np.int16) - drawn[name])
            rms = float(np.sqrt(np.mean(by.astype(np.float32) ** 2)))
            hold(rms < 0.1 and (name != "meshes" or not unlike(pixels(master), drawn[name])), f"{name}: preset master-1080p's frames are {rms:.4f} rms from "
                 f"preview's, {int(by.max())} at most ({result['encode']['seconds']:.2f} s)")
        other = {**env, "PALLADION_2D": "tier0"}
        for name in ("shapes", "both", "curved"):
            before, video = pid(env), scratch / f"{name}-other.mkv"
            _, ours, _ = b.master(packages[name], video, "--sink", "readback")  # its chunks are in the store from here on
            result, listing, _ = Bench(scratch, other, "preview", a.size).master(packages[name], video, "--sink", "readback")
            its = pixels(video)[60]
            again, back, _ = b.master(packages[name], video, "--sink", "readback")
            wrong = unlike(pixels(video), drawn[name])
            hold(result["encode"]["kept"] == 0 and not any(c["made"] for c in back["chunks"]) and pid(env) == before and
                 listing["render_epoch"] != ours["render_epoch"] == back["render_epoch"] and
                 not {f["render_key"] for f in listing["frames"]} & {f["render_key"] for f in ours["frames"]} and
                 not wrong, f"{name}: two 2D functions from one daemon and one store, and each function's chunks and keys its own{wrong}")
            png = scratch / f"{name}-other.png"
            p = run("frame", packages[name], "--preset", "preview", "--size", a.size, "--frame", 60, "--png", png, env=other)
            hold(p.returncode == 0 and not unlike(picture(png), its), f"{name}: `frame` draws with the other too {p.stderr.strip()[-200:]}")
        if encoder and sys.platform != "darwin":
            tall, tight, loose = dict(size="3840x2160"), scratch / "tall.mp4", scratch / "tall.mkv"
            b.master(packages["shapes"], loose, "--sink", "readback", **tall)
            original = None
            shown = []
            for again, bits in ((False, 8), (True, 8), (False, 10)):
                result, listing, _ = b.master(packages["shapes"], tight, "--bits", str(bits), **tall)
                files, table = b.files(listing), scratch / "tall.txt"
                counts = [n for f in files for n in slices(f.read_bytes())]
                out_of([tool("ffmpeg"), "-v", "error", "-i", tight, "-i", loose, "-lavfi",
                        # By their number: the two files round a frame's time differently.
                        "[0:v]settb=1/60,setpts=N[a];[1:v]settb=1/60,setpts=N,scale=out_color_matrix=bt709:out_range=tv,"
                        f"format={'yuv420p10le' if bits == 10 else 'yuv420p'}[b];[a][b]psnr=stats_file=" + str(table),
                        "-f", "null", "-"])
                near = [float(v) for v in re.findall(r"psnr_y:(\S+)", table.read_text())]
                shown.append(frame_md5(tight))
                if not again:
                    original = files[-1].read_bytes()
                last = listing["chunks"][-1]
                # The moving outline soon reaches a cut. Exercise cells and the fallback without requiring a
                # particular share: whole pictures have at most two slices (one per engine).
                hold(len(files) > 1 and len(near) == len(counts) == lengths["shapes"] and min(counts) <= 2 < max(counts) and
                     min(near) > 40 and result["encode"]["kept"] == (last["first"] if again else 0) and
                     (not again or (original == files[-1].read_bytes() and shown[0] == shown[1])),
                     f"at 4K, {bits} bits, {sum(n > 2 for n in counts)} of {len(counts)} pictures have more than two slices, in {len(files)} chunks, "
                     f"{result['encode']['kept']} frames of them kept: {min(near):.1f} dB at least")
                shutil.rmtree(files[-1].parent)
            # In contrast, the light never leaves the same small disc. Every picture should be in cells.
            _, listing, _ = b.master(scene("pulse", PULSE + RUN), scratch / "pulse.mp4", "--bits", "10", **tall)
            counts = [n for f in b.files(listing) for n in slices(f.read_bytes())]
            hold(len(counts) == 30 and min(counts) > 2,
                 f"at 4K a light changing in place stays in cells: {sum(n > 2 for n in counts)} of {len(counts)} pictures")
        for its, preset, says in (({**env, "PALLADION_2D": "fast"}, "preview", "PALLADION_2D=fast"),
                                  (env, "shared", "preset shared"),  # which the loop has no 3D view for either
                                  ({**present, "PALLADION_2D": "coverage2d"}, "preview", "the present renderer has one 2D function"),
                                  ({**unset, "PALLADION_2D": "coverage2d"}, "shared", "preset shared")):
            p = run("master", packages["shapes"], "--preset", preset, "--size", a.size, "--sink", "readback", "--out",
                    scratch / "no.mkv", env=its)
            hold(p.returncode == 1 and says in p.stderr and not (scratch / "no.mkv").exists(),
                 f"a 2D function that would not draw: refused, {p.stderr.strip().splitlines()[-1][:200]}")
        for name, package in packages.items():
            count, raw, listing = lengths[name], scratch / f"{name}-raw", json.loads((scratch / f"{name}.mkv.json").read_text())
            keys = [f["render_key"] for f in listing["frames"]]
            p = run("render", package, "--preset", "preview", "--size", a.size, "--out", raw)
            if p.returncode:
                hold(False, f"{name}: render: {p.stderr.strip()[-300:]}")
                continue
            frames = json.loads((raw / "frames.json").read_text())["frames"]
            wrong = unlike(np.stack([np.fromfile(raw / f["file"], np.uint8).reshape(height, width, 4) for f in frames]), drawn[name])
            hold(f"rendered {len(set(keys))} of {count} " in p.stdout and [f["render_key"] for f in frames] == keys and not wrong,
                 f"{name}: `render` writes the video's {count} frames, {len(set(keys))} of them drawn, under its keys{wrong}")
            at = [count - 1, count // 2, 0, count // 2]
            (scratch / "frames.json").write_text(json.dumps([{"v": 1, "frame": k} for k in at]))
            p = run("keys", package, "--preset", "preview", "--size", a.size, "--frames", scratch / "frames.json")
            hold(p.returncode == 0 and [f["render_key"] for f in json.loads(p.stdout)["frames"]] == [keys[k] for k in at],
                 f"{name}: `keys` gives them too {p.stderr.strip()[-200:]}")
            png = scratch / f"{name}.png"
            p = run("frame", package, "--preset", "preview", "--size", a.size, "--frame", at[1], "--png", png)
            shown = p.returncode == 0 and pixels(png)
            wrong = "" if shown is False else unlike(shown[0], drawn[name][at[1]])
            hold(shown is not False and not wrong, f"{name}: `frame` is the video's frame {at[1]} {p.stderr.strip()[-200:]}{wrong}")
            sheet, wrong, cells = scratch / f"{name}-sheet.png", [], []
            p = run("sheet", package, "--preset", "preview", "--size", a.size, "--out", sheet, "--no-cache")
            if p.returncode == 0:
                cells = json.loads(Path(f"{sheet}.json").read_text())["cells"]
                whole = picture(sheet)
                for c in cells:
                    cell = cell_of(whole, c["cell"])[..., :3]
                    if off := unlike(cell, filtered(drawn[name][c["frame"]], *cell.shape[:2])):
                        wrong.append(f"frame {c['frame']}{off}")
            hold(not wrong and len(cells) == 12, f"{name}: `sheet` shows twelve of them, each the video's frame made smaller "
                 f"{'(not: ' * bool(wrong) + ', '.join(wrong) + ')' * bool(wrong)}{p.stderr.strip()[-200:]}")
        odd = scratch / "odd.png"
        p = run("frame", packages["both"], "--preset", "preview", "--size", "854x480", "--frame", 60, "--png", odd)
        hold(p.returncode == 0 and picture(odd).shape == (480, 854, 4),
             f"a picture of a size no video has {p.stderr.strip()[-200:]}")
        # The daemon keeps its engine, with the meshes, the products and the buffer sizes of what came before.
        other = scene("edited", SOLID + BOTH.replace("a box, moved", "a box, edited") + RUN)
        asked = [(command, of, size) for command, of, size in
                 (("frame", packages["both"], a.size), ("frame", other, a.size), ("sheet", packages["shapes"], a.size),
                  ("frame", packages["bowl"], "854x480"), ("master", other, a.size), ("sheet", other, "320x180"))]

        def answer(k: int, its: dict) -> np.ndarray:
            command, of, size = asked[k]
            out = scratch / f"answer.{'mkv' if command == 'master' else 'png'}"
            where = {"frame": ("--no-cache", "--frame", 60, "--png"), "sheet": ("--no-cache", "--out"),
                     "master": ("--sink", "readback", "--no-cache", "--out")}[command]
            p = run(command, of, "--preset", "preview", "--size", size, *where, out, env=its)
            if p.returncode:
                hold(False, f"{command} {of.name}: {p.stderr.strip()[-300:]}")
                return np.zeros((0, 1, 1, 4), np.uint8)
            return pixels(out) if command == "master" else picture(out)

        new = []
        for k in range(len(asked)):
            its, _, _ = daemon(f"new{k}")
            new.append(answer(k, its))
            run("daemon", "stop", env=its)
        before = pid(env)
        turns = [new[k].size > 0 and not unlike(answer(k, env), new[k])
                 for k in (*range(len(asked)), *reversed(range(len(asked))))]
        hold(all(turns) and len({v.tobytes() for v in new}) == len(new) and pid(env) == before,
             f"pictures, sheets and a video of four packages in turn, one of them edited, are a new daemon's ({turns.count(True)} of "
             f"{len(turns)}; not: {', '.join(f'{asked[k][0]} {asked[k][1].parent.parent.name}' for k, ok in zip((*range(len(asked)), *reversed(range(len(asked)))), turns) if not ok)})")
        for name in ("both", "shapes"):
            at, sized = [(x, y) for y in range(10, 180, 20) for x in range(10, 320, 20)], ("--preset", "preview", "--size", "320x180")
            p = run("render", packages[name], "--entity", *sized, "--frames", "60", "--out", scratch / name)
            q = run("pick", packages[name], *sized, "--frame", 60, *(f for x, y in at for f in ("--at", f"{x},{y}")))
            hold(p.returncode == q.returncode == 0, f"{name}: `render --entity` and `pick` {(p.stderr + q.stderr).strip()[-300:]}")
            ids = np.fromfile(scratch / name / "frames/000060.entity", np.uint32).reshape(180, 320)
            picked = json.loads(q.stdout)["picked"]
            hold([k["entity"] for k in picked] == [int(ids[y, x]) for x, y in at] and len({k["node"] for k in picked}) > 1,
                 f"{name}: `pick` names what `render --entity` has at {len(at)} pixels, {len({k['node'] for k in picked})} nodes")
        # 90 frames of motion, then 60 that hold. One daemon plans them all, so the frame keys it remembers are asked for too.
        small, small_at = "320x180", (320, 180)

        def blurred(*flags, of=packages["both"]) -> tuple[dict, list[str], np.ndarray, str]:
            video = scratch / "blurred.mkv"
            result, listing, said = b.master(of, video, "--sink", "readback", *flags, size=small)
            return result["encode"], [c["key"] for c in listing["chunks"]], pixels(video, *small_at), said

        def programs(shutter: str) -> np.ndarray:
            oracle = scratch / "blurred.rgba"
            out_of([ROOT / "build/release/bin/pld-source-runs", packages["both"], *small_at, shutter, 0, 150, oracle],
                   env={**env, "PALLADION_GPU_ADAPTER": measured["both"]["device"].split(" ", 1)[1]})
            return np.fromfile(oracle, np.uint8).reshape(-1, *reversed(small_at), 4)

        by_views = sys.platform != "darwin"
        _, sharp_keys, sharp, _ = blurred()
        shots = {f: blurred(*f.split()) for f in ("--shutter-steps 4", "--shutter-angle 90", "--shutter-angle 360")}
        every = [set(sharp_keys), *(set(keys) for _, keys, _, _ in shots.values())]
        hold(sum(map(len, every)) == len(set().union(*every)), "another shutter: other chunk keys")
        for flags, drawn_as in (("--shutter-steps 4", "4/180"), ("--shutter-angle 90", "8/90" + "/two" * by_views)):
            encode, _, shown, _ = shots[flags]
            moving = np.any(shown != sharp, axis=(1, 2, 3))
            hold(encode["kept"] == 0, f"{flags}: no chunk of another shutter is taken for its own ({encode['kept']})")
            wrong = unlike(shown, programs(drawn_as))
            hold(not wrong, f"{flags}: the bytes of the loop's own program, drawn as {drawn_as}{wrong}")
            wrong = unlike(shown[90:], sharp[90:])
            hold(moving[10:80].all() and not wrong, f"{flags}: blurred where something moves, and the picture of no blur where nothing does{wrong}")
        _, eight, _, _ = blurred("--shutter-angle", "90", "--shutter-steps", "8")
        hold((eight == shots["--shutter-angle 90"][1]) != by_views, "an angle alone and eight plain steps of it: "
             + ("each its own chunks" if by_views else "one video"))
        for flags, keys in (("--shutter-steps 4 --shutter-angle 180", shots["--shutter-steps 4"][1]),
                            ("--shutter-steps 1", sharp_keys), ("--shutter-angle 90 --shutter-steps 1", sharp_keys)):
            encode, theirs, _, _ = blurred(*flags.split())
            hold(theirs == keys and encode["rendered"] == 0, f"{flags}: the chunks there are already")
        # What draws a picture for every step says so once, with its reason, by the frames of the video; also of chunks kept.
        hazy = SOLID + BOTH + 's.add(P.Haze(half_at=30, key="fog"))\n'
        mist = scene("mist", hazy + RUN)
        framed = scene("framed", hazy + "s.add(P.InWorld(P.Square(1, stroke_width=6)).shift(P.LEFT * 2))\n" + RUN)
        for package, flags, reason in ((packages["both"], ("--shutter-steps", "4"), "as 4 whole pictures each, because `--shutter-steps 4` asks for them"),
                                       (packages["both"], ("--shutter-angle", "90"), "" if by_views else "because a Mac has no quicker way yet"),
                                       (mist, ("--shutter-angle", "90"), "" if by_views else "because a Mac"),
                                       (framed, ("--shutter-angle", "90"), "as 8 whole pictures each, because a flat drawing with an outline, a gradient or an "
                                        "effect stands in 3D with something in the air: the " if by_views else "because a Mac")):
            for kept in (False, True):
                encode, _, _, said = blurred(*flags, *([] if kept or package != packages["both"] else ["--no-cache"]), of=package)
                told = [d["message"] for d in encode["diagnostics"] if d["code"] == "BLUR_IN_STEPS"]
                fine = len(told) == bool(reason) and (not reason or (told[0].startswith("Motion blur drew 90 frames, 0-89 (0-1.5 s), as ") and reason in told[0]))
                hold(fine and said.count("BLUR_IN_STEPS") == len(told) and all(("An earlier run drew them" in t) == kept for t in told),
                     f"{package.parent.parent.name} {' '.join(flags)}{', kept' * kept}: {told or 'nothing to say of its blur'}")
        film, video = Bench(scratch, env, "master-1080p", small), scratch / "film.mkv"

        def finished(name: str, *flags) -> tuple[dict, list[str], np.ndarray]:
            result, listing, _ = film.master(packages[name], video, "--sink", "readback", *flags)
            return result["encode"], [c["key"] for c in listing["chunks"]], pixels(video, *small_at)

        _, _, still = finished("both", *SHARP)
        _, half, moving = finished("both", "--shutter-angle", "180")
        unsaid, keys, shown = finished("both")
        hold(np.array_equal(shown, moving) and unlike(shown, still) and keys == half and unsaid["rendered"] == 0 and
             (unsaid["blur_steps"], unsaid["blur_refused"]) == (0 if by_views else 8, None),
             f"nothing said of a shutter: a finished video with 3D has 180 degrees, of {unsaid['blur_steps'] or 'no'} separate pictures")
        if not by_views:
            def with_room(mb: int, *flags, sink: str = "readback") -> tuple[subprocess.CompletedProcess, Path]:
                its = {**env, "PALLADION_RUNTIME_DIR": str(runtime / f"room{mb}"), "PALLADION_LOOP_FRAMES_MB": str(mb)}
                if its not in its_own:
                    its_own.append(its)
                out = scratch / ("room.mp4" if sink == "hardware" else "room.mkv")
                out.unlink(missing_ok=True)
                return run("master", packages["both"], "--preset", "master-1080p", "--size", small, "--sink", sink, "--no-cache", "--json",
                           "--out", out, *flags, env=its), out
            # What a refused frame says that it needs is more than it takes: where its room is short, what other frames read too is
            # made before it and by itself. So the blurred one's is asked of the attempt that `master` makes where there is enough.
            each = [int(re.search(says, with_room(mb, *flags)[0].stderr)[1]) for says, mb, flags in (
                (r"a frame needs (\d+) MB of the card, more than the 1 MB", 1, SHARP), (r"the heaviest takes (\d+) MB of the", 1024, ()))]
            between = sum(each) // 2
            hold(each[0] <= between < each[1], f"a blurred frame takes {each[1]} MB, more than the {each[0]} that a sharp one needs")
            p, out = with_room(between)
            hold(p.returncode == 0 and (e := json.loads(p.stdout)["encode"])["blur_steps"] == 0 and "a blurred frame needs" in e["blur_refused"]
                 and "DRAWN_SHARP" in p.stderr and "tried before the first" in e["blur_refused"] and np.array_equal(pixels(out, *small_at), still),
                 f"with {between} MB: the sharp video, and why: {p.stderr.strip()[-400:]}")
            p, out = with_room(between, "--shutter-angle", "180")
            hold(p.returncode == 1 and "could ever hold" in p.stderr and "--shutter-steps 1 draws it sharp" in p.stderr and not out.exists(),
                 f"asked for by its angle: refused, with the ways out: {p.stderr.strip()[-300:]}")
            dips = scene("dips", SOLID + DIPS + RUN)
            for flags in ((), ("--shutter-angle", "180")):
                p = run("master", dips, "--preset", "master-1080p", "--size", small, "--sink", "readback", "--no-cache", "--json", "--out", scratch / "dips.mkv", *flags)
                why = json.loads(p.stdout)["encode"]["blur_refused"] if p.returncode == 0 else p.stderr
                hold(bool(flags) == (p.returncode != 0) and (flags or "a moment of its blurred frames" in (why or "")),
                     f"a frame that has no picture at one moment, {' '.join(flags) or 'nothing said'}: {(why or '')[-300:]}")
            if encoder:
                told, seen = [], []
                for flags in ((), SHARP):
                    p, out = with_room(between, *flags, sink="hardware")
                    told.append(json.loads(p.stdout)["encode"]["blur_refused"] if p.returncode == 0 else p.stderr[-300:])
                    seen.append([c["key"] for c in json.loads(Path(f"{out}.json").read_text())["chunks"]] if p.returncode == 0 else p.stderr)
                hold("a blurred frame needs" in (told[0] or "") and told[1] is None and seen[0] == seen[1],
                     f"the same of the hardware sink, whose film is planned while it is drawn: {told}")
        _, _, flat = finished("shapes", *SHARP)
        hold(np.array_equal(finished("shapes")[2], flat), "and one of shapes none")
        (scratch / "mixed.film.json").write_text(json.dumps({"format": "palladion.film/2", "rate": [60, 1], "music": [], "passages": [], "shots": [
            {"name": n, "package": os.path.relpath(packages[n], scratch), "package_hash": package_hash(packages[n]),
             "first": 0, "end": lengths[n]} for n in ("shapes", "both")]}))
        mixed, _, _ = film.master(scratch / "mixed.film.json", video, "--sink", "readback", "--no-cache")
        hold(mixed["encode"]["jobs"] == 1 and np.array_equal((seen := pixels(video, *small_at))[:len(flat)], flat) and
             not unlike(seen[len(flat):], shown),
             f"a film of the two is each of them, in {mixed['encode']['jobs']} job")
        # A dissolve, as a finished film has it: a flat shot, which has no shutter, into one in 3D through it; and of a film
        # that is flat throughout into a shot with a shader of its author's.
        packages["inked"], lengths["inked"] = scene("inked", INKED + RUN, **{"look.slang": LOOK}), 60
        _, _, inked = finished("inked")
        hold(np.abs(inked[-1].astype(int) - inked[-1][0, 0]).max() > 50 and inked[0][0, 0, 1] > 60, "a shader draws a finished video's flat frames")
        its, _, log = daemon("stills")
        came = all(run("frame", packages["inked"], "--preset", "preview", "--frame", f, "--size", a.size, "--png", scratch / f"still{f}.png", env=its).returncode == 0
                   for f in (10, 40))
        brings = [int(n) for n in re.findall(r"the package brings (\d+) pipelines", log.read_text())]
        run("daemon", "stop", env=its)
        hold(came and len(brings) == 2 and brings[0] > 0 == brings[1], f"a still at another time asks for no pipelines but the first's: {brings}")
        n = 30
        w = (np.arange(n) + 1)[:, None, None, None] / (n + 1)
        for name, after in (("both", shown), ("inked", inked)):
            (scratch / "mixed.film.json").write_text(json.dumps({"format": "palladion.film/2", "rate": [60, 1], "music": [],
                "passages": [{"after": 0, "kind": "dissolve", "frames": n}], "shots": [
                {"name": x, "package": os.path.relpath(packages[x], scratch), "package_hash": package_hash(packages[x]),
                 "first": 0, "end": lengths[x]} for x in ("shapes", name)]}))
            mixed, _, _ = film.master(scratch / "mixed.film.json", video, "--sink", "readback", "--no-cache")
            seen = pixels(video, *small_at)
            off = np.abs(seen[len(flat) - n:len(flat)] - (flat[-n:] * (1 - w) + after[:n] * w)).max()
            hold(mixed["encode"]["jobs"] == 1 and off <= 2 and np.array_equal(seen[:len(flat) - n], flat[:-n]) and
                 not unlike(seen[len(flat):], after[n:]),
                 f"a dissolve from shapes into {name}: each of its frames is the two videos' mixed, off by {off:.2f}, and the others are theirs")
        png = scratch / "blurred.png"
        p = run("frame", packages["both"], "--preset", "preview", "--size", small, "--shutter-angle", 90, "--frame", 30, "--png", png)
        hold(p.returncode == 0 and not unlike(picture(png), shots["--shutter-angle 90"][2][30]),
             f"`frame` with a shutter is that video's frame {p.stderr.strip()[-200:]}")
        worker = scratch / "worker"
        p = run("chunks", packages["both"], "--size", small, "--sink", "readback", "--shutter-angle", 90, "--out", worker)
        mine, _, _, _ = blurred("--shutter-angle", "90", "--no-cache", "--chunks", str(worker))
        other, _, _, said = blurred("--no-cache", "--chunks", str(worker))
        hold(p.returncode == 0 and mine["rendered"] == 0 and mine["chunks_taken"] and not other["chunks_taken"] and
             f"{worker} holds none of this video's chunks" in said, "a worker's chunks of another shutter: said, and not taken")
        p = run("daemon", "status", env={**env, "PALLADION_FRAME_PATH": "fast"})
        hold(p.returncode != 0 and "PALLADION_FRAME_PATH=fast" in p.stderr, "another value of the variable: refused by name")

        if not a.alone:
            packages["sunlit"], lengths["sunlit"] = scene("sunlit", SUNLIT + RUN), 150
            b.master(packages["sunlit"], scratch / "sunlit.mkv", "--sink", "readback")
            drawn["sunlit"] = pixels(scratch / "sunlit.mkv")
            loops, made, epochs = pid(env), True, {json.loads((scratch / "shapes.mkv.json").read_text())["render_epoch"]}
            for name in ("shapes", "sunlit"):
                result, listing, _ = b.master(packages[name], scratch / f"{name}-present.mkv", "--sink", "readback", env=present)
                epochs.add(listing["render_epoch"])
                made &= result["encode"]["kept"] == 0
            hold(pid(present) != loops and pid(env) == loops and len(epochs) == 2 and made,
                 "one build, two daemons side by side, and neither takes a chunk of the other's")

            def refusals() -> int:
                return sum(f.read_text(errors="replace").count("FRAME_LOOP_REFUSED") for f in runtime.rglob("*.log"))

            both, video = pid(present), scratch / "unset.mkv"
            for name in ("shapes", "both", "sunlit"):
                still = run("render", packages[name], "--size", a.size, "--frames", "0-3", "--out", scratch / "raw", env=unset)
                result, _, said = b.master(packages[name], video, "--sink", "readback", "--no-cache", env=unset)
                hold(still.returncode == 0 and pid(unset) == both and result["encode"]["renderer"] == "loop" and
                     result["encode"]["loop_refused"] is None and not unlike(pixels(video), drawn[name]),
                     f"{name}: neither variable set: the loop's frames, from the present renderer's daemon")
            result, _, said = b.master(packages["sunlit"], video, "--sink", "readback", "--cache-write", env=unset)
            hold(result["encode"]["renderer"] == "present" and result["encode"]["loop_refused"] is None and
                 result["encode"]["kept"] + result["encode"]["rendered"] > 0 and refusals() == 0,
                 "--cache-write asks for the present renderer; nothing was refused so far")
            result, _, said = Bench(scratch, unset, "shared", a.size).master(packages["sunlit"], video, "--sink", "readback")
            hold(result["encode"]["renderer"] == "present" and "preset shared" in result["encode"]["loop_refused"] and
                 "FRAME_LOOP_REFUSED" in said and refusals() == 1 and len(pixels(video)) == lengths["sunlit"],
                 f"preset shared: the present renderer's, and why: {result['encode']['loop_refused'][:160]}")
            its = {**unset, "PALLADION_RUNTIME_DIR": str(runtime / "small"), "PALLADION_LOOP_FRAMES_MB": "1"}
            its_own.append(its)
            result, listing, said = b.master(packages["sunlit"], video, "--sink", "readback", "--no-cache", env=its)
            theirs = pixels(scratch / "sunlit-present.mkv")
            hold(result["encode"]["renderer"] == "present" and "could ever hold" in result["encode"]["loop_refused"] and
                 "FRAME_LOOP_REFUSED" in said and refusals() == 2 and np.array_equal(pixels(video), theirs) and
                 len({c["render_epoch"] for c in listing["chunks"]}) == 1,
                 f"frames that never fit: all the present renderer's, and why: {result['encode']['loop_refused'][:160]}")
            p = run("master", packages["sunlit"], "--size", a.size, "--sink", "readback", "--no-cache", "--out", scratch / "no.mkv",
                    env={**its, "PALLADION_FRAME_PATH": "loop"})
            hold(p.returncode == 1 and "could ever hold" in p.stderr and not (scratch / "no.mkv").exists(),
                 "asked for the loop by name: the same frames are refused")
            if encoder:
                video, seen = scratch / "depth.mp4", {}
                def of_depth(its: dict[str, str], *flags: str, preset: str = "master-1080p") -> tuple[int, str, str | None, str]:
                    e = Bench(scratch, its, preset, a.size).master(packages["sunlit"], video, "--no-cache", *flags)[0]["encode"]
                    kind = out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=pix_fmt",
                                   "-of", "csv=p=0", video]).stdout.decode().strip()
                    hold(kind == ("yuv420p10le" if e["bits"] == 10 else "yuv420p"), f"{e['bits']} bits said, {kind} made")
                    return e["bits"], e["renderer"], e["bits_refused"], e["loop_refused"] or ""
                chosen = of_depth(unset), of_depth(unset, "--bits", "8"), of_depth(unset, "--cache-write"), of_depth(unset, preset="preview")
                # The present renderer writes its 8 bits into a stream of 10, but on a Mac (chunks.cpp, kPresentStreamsTen).
                depth = 8 if sys.platform == "darwin" else 10
                hold([c[:2] for c in chosen] == [(10, "loop"), (8, "loop"), (depth, "present"), (8, "loop")] and
                     not any(c[2] or c[3] for c in chosen),
                     f"a finished preset has 10 bits by default, and none that is a quick look or asks for 8: {chosen}")
                small_loop = of_depth({**unset, "PALLADION_RUNTIME_DIR": its["PALLADION_RUNTIME_DIR"], "PALLADION_LOOP_FRAMES_MB": "1"})
                hold(small_loop[:2] == (depth, "present") and bool(small_loop[2]) == (depth == 8) and "could ever hold" in small_loop[3],
                     f"a scene that the loop refuses is the present renderer's, in a stream of {depth} bits")
                stop(its)  # each holds gigabytes
                for mb in (4, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512):  # 8 bits take half of what 10 do
                    own = {**unset, "PALLADION_RUNTIME_DIR": str(runtime / f"rings-{mb}"), "PALLADION_LOOP_RINGS_MB": str(mb)}
                    its_own.append(own)
                    seen[mb] = of_depth(own)
                    if seen[mb][:2] == (8, "loop"):
                        p = run("master", packages["sunlit"], *SHARP, "--preset", "master-1080p", "--size", a.size, "--no-cache", "--bits", "10",
                                "--out", scratch / "no.mp4", env=own)
                        hold(p.returncode == 1 and "ring" in p.stderr and not (scratch / "no.mp4").exists(),
                             f"--bits 10 with no room for it: refused, {p.stderr.strip()[-200:]}")
                    stop(own)
                    if seen[mb][:2] == (10, "loop"):
                        break
                kinds = [s[:2] for s in seen.values()]
                hold(kinds == sorted(kinds, key=[(8, "present"), (8, "loop"), (10, "loop")].index) and (8, "loop") in kinds and
                     kinds[-1] == (10, "loop") and all(bool(s[2]) == (s[0] == 8) for s in seen.values()),
                     f"no room for the surfaces of 10 bits: a video of 8, and why: {seen}")
        its, p, _ = daemon("tight", PALLADION_RESIDENT_LIMIT="256")
        full = run("render", packages["both"], "--preset", "preview", "--size", small, "--out", scratch / "full", env=its)
        after = run("render", packages["shapes"], "--preset", "preview", "--size", small, "--out", scratch / "after", env=its)
        hold(full.returncode == 1 and after.returncode == 0 and p.poll() is None and
             all(w in full.stderr for w in ("scene frame ", "over the resident limit of 256", "view3d.mesh", "without PALLADION_FRAME_PATH=loop")),
             f"meshes with no room: refused by name, and the next request drawn {full.stderr.strip()[-300:]}")
        stop(its)
        # A new daemon opens the device beside its first job, whatever that is, and once.
        def opened(log: Path) -> tuple[int, int]:
            said = log.read_text()
            return said.count("palladiond: device: "), said.count("pipelines were ready")

        def first_picture(name: str, its: dict) -> subprocess.CompletedProcess:
            return run("frame", packages["both"], "--preset", "preview", "--size", small, "--frame", "0", "--png", scratch / f"{name}.png",
                       env=its)

        # How long a daemon may take over its set of pipelines: 944 s on an L4 whose driver had none of them, 312 s for a second
        # daemon there. Pictures come in 4 to 5 s all the while.
        SET_S = 1800

        # A picture waits for its own pipelines, so the last of a set may come after it.
        def until(log: Path, sets: int) -> tuple[int, int]:
            for _ in range(SET_S * 50):
                if opened(log)[1] >= sets:
                    break
                time.sleep(0.02)
            return opened(log)

        its, p, log = daemon("ahead")
        fine = run("lint", packages["both"], env=its).returncode == 0
        ahead = until(log, 1)
        fine &= first_picture("ahead", its).returncode == 0 and opened(log) == (1, 1)
        run("daemon", "stop", env=its)
        its, p2, log = daemon("drawing")
        meanwhile = first_picture("drawing", its).returncode == 0 and until(log, 1) == (1, 1)
        # A master's preset, asked for while a preview's pipelines are made, makes only what that one hasn't.
        shutil.rmtree(scratch / "cold", ignore_errors=True)
        run("daemon", "stop", env=its)
        its, p5, log = daemon("master", PALLADION_CACHE_DIR=str(scratch / "cold"))
        meanwhile &= run("frame", packages["both"], "--preset", "master-1080p", "--frame", "0", "--png", scratch / "m.png", env=its).returncode == 0
        until(log, 2)
        made = [int(n) for n in re.findall(r"pipelines were ready in [\d.]+ s, (\d+) of them made", log.read_text())]
        meanwhile &= len(made) == 2 and (sys.platform == "darwin" or made[1] < made[0] // 2)
        run("daemon", "stop", env=its)
        its, p3, log = daemon("barely")
        run("lint", packages["both"], env=its)
        run("daemon", "stop", env=its)
        daemons, without = [p, p2, p3, p5], "not asked"
        if sys.platform != "darwin":  # where the system names the device, and no variable can take it away
            its, p4, log = daemon("none", PALLADION_GPU_ADAPTER="no such device")
            without = run("lint", packages["both"], env=its).returncode == 0
            why = first_picture("none", its)
            without &= why.returncode == 1 and "no device on this host" in why.stderr and p4.poll() is None
            run("daemon", "stop", env=its)
            daemons.append(p4)
        bad = [ends(x) for x in daemons]
        hold(fine and ahead == (1, 1) and meanwhile and without and not any(bad),
             f"a new daemon opens the device once, beside its first job: {ahead}, for a picture at once: {meanwhile}, with {made} pipelines for a preview and a master, without a "
             f"device: {without} ({bad})")

        # What a daemon made is there for the next one, of whatever project, though it was killed at once. A Mac's system
        # keeps a program's by itself, and the CPU's driver keeps none.
        if sys.platform != "darwin":
            took, files = [], lambda: {f: f.read_bytes() for f in (scratch / "user/palladion/pipelines").rglob("*.bin")}
            sound = True
            for turn in ("killed", "after"):
                its, p, log = daemon(turn, PALLADION_CACHE_DIR=str(scratch / turn), XDG_CACHE_HOME=str(scratch / "user"))
                t = time.perf_counter()
                sound &= first_picture(turn, its).returncode == 0
                took.append(time.perf_counter() - t)
                if "llvmpipe" in log.read_text():
                    left = {}
                    run("daemon", "stop", env=its)
                    break
                if turn == "killed":
                    p.kill()
                    p.wait()
                    left = files()
                    cut = max(left, key=lambda f: len(left[f]), default=None)
                    if cut:
                        os.truncate(cut, len(left[cut]) // 2)
                else:
                    def whole() -> bool:
                        now = files()
                        # The driver's data for the one made anew may be a few bytes longer or shorter than before.
                        return bool(left) and all(len(now[f]) > len(b) // 2 if f == cut else now[f] == b for f, b in left.items())

                    # The one cut short may be of no use to this picture: then it is made anew while nobody asks.
                    for _ in range(9000):
                        if whole():
                            break
                        time.sleep(0.02)
                    sound &= whole()
                    run("daemon", "stop", env=its)
                    sound &= not ends(p)
            if left or not sound:
                hold(sound, f"a killed daemon leaves its {len(left)} pipelines, {sum(map(len, left.values())) / 1e6:.1f} MB, to the next one, which writes the one "
                            f"cut short whole again: a first picture in {took[0]:.2f} s, then {took[1]:.2f}")

        # The ways a daemon ends, each with an encoder open where the device has one. `daemon stop` kills one that does not.
        # Of a preset other than the one that a new daemon opens with, so that the log tells whose pipelines are ready.
        master = ("master", packages["shapes"], "--preset", "master-1080p", *SHARP, "--sink", "hardware" if encoder else "readback", "--no-cache", "--out",
                  scratch / f"ends.{'mp4' if encoder else 'mkv'}")
        MASTERS = r"pipelines were ready in ([\d.]+) s, \d+ of them made: \w+, formulas by Kernel"

        def ready(log: Path) -> float:
            for _ in range(SET_S * 50):
                if found := re.search(MASTERS, log.read_text()):
                    return float(found[1])
                time.sleep(0.02)
            raise SystemExit(f"{log}: the pipelines were never ready:\n{log.read_text()[-3000:]}")

        its, p, log = daemon("told")
        made = run(*master, "--size", a.size, env=its).returncode == 0
        found = ready(log)
        stopped = [run("daemon", "stop", env=its)]
        bad = [ends(p)]
        its, p, log = daemon("idle", PALLADION_DAEMON_IDLE_EXIT="3")
        made &= run(*master, "--size", a.size, env=its).returncode == 0
        bad.append(ends(p))
        during = True
        if encoder:  # the CPU takes longer over a chunk than `daemon stop` waits for one
            # Long enough: an L4 that has its pipelines draws 440 such frames in 1.2 s.
            longer = [b.beats("longer", [(1, 900), (2, 900)]) if x is packages["shapes"] else x for x in master]
            its, p, log = daemon("during")
            client = subprocess.Popen([str(x) for x in (BIN / "palladion", *longer, "--size", "3840x2160")], env=its,
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            # What no frame asks for is made while nobody draws, so the log doesn't tell when this one does.
            while client.poll() is None and "palladiond: device: " not in log.read_text():
                time.sleep(0.02)
            time.sleep(1.5)
            during = client.poll() is None
            stopped.append(run("daemon", "stop", env=its))
            bad.append(ends(p))
            client.wait()  # it goes on with a daemon of its own
        hold(made and during and not any(bad) and not any("killed" in x.stdout + x.stderr for x in stopped),
             f"the loop's daemon ends in order: told to after a master, whose set of pipelines was ready in {found:.2f} s, idle after one{', told to during one' * encoder} "
             f"({bad}, drawn: {made}, stopped while it drew: {during}, {[(x.stdout + x.stderr).strip()[-120:] for x in stopped]})")
        measured.update(encoder=encoder, failed=failed)
        (a.out / "loop-check.json").write_text(json.dumps(measured, indent=2) + "\n")
    finally:
        for s in (signal.SIGTERM, signal.SIGHUP, signal.SIGINT):
            signal.signal(s, signal.SIG_IGN)
        stop(env, present, *its_own)
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(runtime, ignore_errors=True)
    print(f"{len(failed)} failed" if failed else "all held")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
