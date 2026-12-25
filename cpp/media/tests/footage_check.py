"""C7's `footage-check`: footage in finished frames (docs/doperpowers/specs/2026-12-25-footage.md), against what an independent
reader, ffmpeg's command, finds in the clip.

- a generated clip fills the frame while its slot lasts, under a camera that moves, each frame of the video showing the
  clip's nearest one; what is drawn over it lies over it, and outside its slot nothing of it is left;
- one that is not bought yet shows its plate for as long;
- on a solid in the light, blurred as it turns, a video is what a still picture of each of its frames is there;
- a shader that reads one reads the frame of its moment;
- frames asked for alone, and in two workers' halves, are the whole video's;
- an author's own file, turned by a tag and with frames missing as a phone's has them, plays upright, each moment showing the frame
  nearest to it, stops and goes on; its sound with it, silent while it stands and falling as it fades;
- another take under the clip's name changes the frames that show it, and no other's key.

    python3 cpp/media/tests/footage_check.py --out DIR

The pictures are 320x180, one of the clip's for each of the frame's, but for the solid's. Runs daemons of its own. Writes
DIR/footage-check.json and pictures of the solid and of what differs from what it should be. Exit 0 when everything holds.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np
from chunk_check import Bench, frame_md5
from film_check import pixels
from master_check import BIN, ROOT, out_of, tool, write_clip_scene

W, H, SHOWN = 320, 180, 60  # the clip's picture, and its frames at 30 a second

# Two seconds of the clip from 0.5 s on, under a square, while the camera closes in on it; then one not bought.
FULL = '''
import palladion as P

s = P.Scene(fps=60)
over = P.Square(.8, fill_color=P.WHITE, fill_opacity=1, stroke_width=0)
s.wait(.5)
clip = s.video("gen/clip", "a test card", duration_s=2)
s.play(clip, P.Succession(P.Wait(1), P.FadeIn(over, run_time=1/60)), s.camera.frame.animate(run_time=2).scale(.5))
s.remove(over)
s.wait(.5)
s.play(s.video("gen/unmade", "nobody has bought this", duration_s=2))
if __name__ == "__main__":
    P.run(s)
'''

# Two seconds of a file, with a stop of half a second in the middle and a fade at the end.
OWN = '''
import palladion as P

s = P.Scene(fps=60)
film = P.VideoMobject("phone.mov", width=128/9)
s.wait(.5)
s.add(film)
s.wait(1)
s.play(film.animate(run_time=0).set(speed=0))
s.wait(.5)
s.play(film.animate(run_time=0).set(speed=1))
s.wait(.5)
s.play(P.FadeOut(film), rate_func=P.linear, run_time=.5)
s.wait(.5)
if __name__ == "__main__":
    P.run(s)
'''

# The file as a node of the core, which the check gives with its pictures (`footage.json`, `stills.npy`): on a board that
# turns, or read by an effect; `still`: 16 frames of the video with one still picture after the other in its place.
PLACED = '''
import json
import sys
from fractions import Fraction
from pathlib import Path

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Footage, Light
from palladion.core.scene import ClipMedia

here = Path(__file__).resolve().parent
digest, size, media = json.loads((here / "footage.json").read_text())
FILE = digest, size, ClipMedia(**{**media, "rate": Fraction(*media["rate"])})
STILLS, PLACE = np.load(here / "stills.npy"), here.name
s = P.Scene(fps=60, fill_light=0)  # light from all round counts a video as grey, and a still by its colours
s.blob_store  # chosen here, where the file is


def video():
    f = Footage(file=FILE)
    f.value = X.time() + 4/30
    return f


def board(still):
    return P.Box(4, .1, 2.25, color=P.ImagePaint(still)).set(roughness=1).rotate(angle.value * .8, axis=P.OUT)


angle = P.ValueTracker(0)
if PLACE == "shader":
    look = P.ShaderEffect("look.slang", "Shown", photo=STILLS[0], smooth=P.ShaderSampler())
    look.node.textures["photo"] = video()
    s.camera.add_effects(look)
    s.wait(16/60)
else:
    sky = Light(kind="environment")
    sky.illuminance = 2.5
    s.add(P.Mobject(sky))
    s.camera.set(look_at=(0, 0, 0), distance=8, azimuth=-70 * P.DEGREES, elevation=12 * P.DEGREES)
    turned = angle.animate(run_time=16/60, rate_func=P.linear).set_value(1)
    if PLACE == "still":
        boards = [board(STILLS[4 + k]) for k in range(8)]
        s.play(turned, P.Succession(*(P.Succession(P.FadeIn(b, run_time=0), P.Wait(2/60), P.FadeOut(b, run_time=0)) for b in boards)))
    else:
        b = board(STILLS[0])
        paint = b.node.maps[0].paint.node
        paint.pixels, paint.footage = None, video()
        paint.add(paint.footage)
        s.add(b)
        s.play(turned)
if __name__ == "__main__":
    P.run(s)
'''

LOOK = '''
import palladion.shader;

struct Shown : IFrameEffect {
    struct Params {
        [Color] Tex2D photo;
        Sampler smooth;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 uv = float2(at.position.x * 9.0 / 128.0 + 0.5, 0.5 - at.position.y / 8.0);
        return float4(p.photo.SampleLevel(p.smooth, uv, 0.0).rgb, 1.0);
    }
};
'''


def card(phase: float) -> np.ndarray:
    """The clip's pictures: colours that run softly, no two frames alike, over eight bars which say the frame's number."""
    y, x = np.mgrid[0:H, 0:W]
    out = np.empty((SHOWN, H, W, 3))
    for k in range(SHOWN):
        for c, (a, b) in enumerate(((1, 0), (0, 1), (1, 1))):
            out[k, :, :, c] = .5 + .35 * np.sin(2 * np.pi * (a * x / W + b * y / H + phase + k / SHOWN))
        for bit in range(8):
            out[k, 120:, bit * 40:(bit + 1) * 40] = .85 if k >> bit & 1 else .15
    return np.rint(out * 255).astype(np.uint8)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="pld-footage-"))
    runtimes = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    environments: list[dict[str, str]] = []
    failed: list[str] = []
    measured: dict = {}
    size = f"{W}x{H}"

    def at(name: str) -> dict[str, str]:
        """An environment with a daemon and a cache of its own."""
        (runtimes / name).mkdir(mode=0o700)
        environments.append({**os.environ, "PALLADION_RUNTIME_DIR": str(runtimes / name), "PALLADION_DAEMON": str(BIN / "palladiond"),
                             "PALLADION_CACHE_DIR": str(scratch / "caches" / name), "PALLADION_BLOB_ROOT": str(scratch / "blobs")})
        return environments[-1]

    def hold(ok: bool, what: str) -> None:
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failed.append(what)

    def picture(name: str, *frames: np.ndarray) -> None:
        """The frames beside one another, in the directory of the results."""
        beside = np.concatenate(frames, 1)
        out_of([tool("ffmpeg"), "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{beside.shape[1]}x{beside.shape[0]}",
                "-i", "-", a.out / f"{name}.png"], input=beside.tobytes())

    def alike(got: np.ndarray, want: np.ndarray, what: str, mean: float, most: int, where=None) -> None:
        """Holds the frames to `want`: so far off in the mean of each frame, and at most, over the pixels `where`."""
        if got.shape != want.shape:
            return hold(False, f"{what}: {got.shape} for {want.shape}")
        off = np.abs(got.astype(int) - want).max(3) * (1 if where is None else where)
        by_frame = off.mean((1, 2))
        k = int(by_frame.argmax())
        measured[what] = {"mean": float(by_frame.max()), "most": int(off.max())}
        ok = by_frame.max() <= mean and off.max() <= most
        if not ok:
            picture(f"differs-{len(failed)}", got[k], want[k])
        hold(ok, f"{what}: at most {by_frame.max():.2f} codes off in a frame's mean, {off.max()} in a pixel (frame {k})")

    def lossless(package: Path, name: str, *flags: str, of: Bench | None = None) -> np.ndarray:
        b = of or bench
        b.master(package, scratch / f"{name}.mkv", "--sink", "readback", "--shutter-steps", "1", *flags)
        return pixels(scratch / f"{name}.mkv", b.size)

    try:
        t0 = time.perf_counter()
        bench = Bench(scratch, at("one"), "preview", size)
        raw = scratch / "card.rgb"
        source = ["-f", "rawvideo", "-pix_fmt", "rgb24", "-s", size, "-r", "30", "-i", raw]
        raw.write_bytes(card(0).tobytes())
        clip = write_clip_scene(scratch / "full", scratch / "blobs", source, SHOWN // 30, FULL)
        read = out_of([tool("ffmpeg"), "-v", "error", "-i", clip, "-map", "0:v:0", "-vf",
                       "scale=in_color_matrix=bt709:in_range=tv:out_range=pc:flags=bilinear+accurate_rnd+full_chroma_int", "-f", "rawvideo",
                       "-pix_fmt", "rgb24", "-"]).stdout
        own = np.frombuffer(read, np.uint8).reshape(-1, H, W, 3)
        hold(len(own) == SHOWN and np.abs(own[1:].astype(int) - own[:-1]).mean((1, 2, 3)).min() > 3, f"the clip: {len(own)} frames, no two alike")

        # The whole frame: 30 frames of nothing, 120 of the clip, 30, and 120 of the plate.
        package = bench.build(scratch / "full")
        seen = lossless(package, "full")
        beside = np.ones((H, W), bool)
        beside[H // 2 - 20:H // 2 + 20, W // 2 - 20:W // 2 + 20] = False
        alike(seen[30:150], own[np.arange(120) // 2], "a clip that fills the frame shows its nearest frame", .75, 8, beside)
        hold((seen[92:150, H // 2, W // 2] == 255).all() and (seen[30:90, H // 2, W // 2] != 255).any(1).all(), "what comes on over it lies over it")
        around = np.concatenate([seen[:30], seen[150:180]])
        hold(len(seen) == 300 and not (around != around[0]).any() and not np.ptp(around[0], (0, 1)).any(), "nothing of it before its slot, nor after")
        plate = seen[180:]
        hold(not (plate != plate[0]).any() and np.ptp(plate[0], (0, 1)).max() > 10, "one that is not bought shows its plate, for as long")

        # The same frames, asked for in other ways.
        md5s = frame_md5(scratch / "full.mkv")
        p = subprocess.run([str(BIN / "palladion"), "render", str(package), "--preset", "preview", "--size", size, "--shutter-steps", "1", "--frames",
                            "97-99", "--no-cache", "--out", str(scratch / "alone")], env=at("two"), capture_output=True, text=True)
        files = sorted((scratch / "alone/frames").glob("*.rgba"))
        hold(p.returncode == 0 and len(files) == 3 and all((np.fromfile(f, np.uint8).reshape(H, W, 4)[..., :3] == seen[int(f.stem)]).all() for f in files),
             f"frames 97 to 99 alone are the video's {p.stderr.strip()[-300:]}")
        halves = []
        for name, frames in (("later", "85:300"), ("sooner", "0:85")):
            halves += ["--chunks", str(scratch / name)]
            out_of([BIN / "palladion", "chunks", package, "--preset", "preview", "--size", size, "--shutter-steps", "1", "--sink", "readback",
                    "--frame-range", frames, "--no-cache", "--out", scratch / name], env=at(name))
        lossless(package, "joined", "--no-cache", *halves)
        hold(frame_md5(scratch / "joined.mkv") == md5s, "two workers' halves join to the same frames")

        # On a solid, and in a shader.
        sys.path[:0] = [str(ROOT / "python")]
        from palladion.generation.generation import clip_media
        from palladion_materializer.ingest import probe_video
        media = clip_media(probe_video(clip))._asdict()
        media["rate"] = [media["rate"].numerator, media["rate"].denominator]
        blob = next(f for f in (scratch / "blobs/sha256").glob("*/*") if f.read_bytes() == clip.read_bytes())
        placed = {}
        for name in ("board", "still", "shader"):
            (scratch / name).mkdir()
            (scratch / name / "scene.py").write_text(PLACED)
            (scratch / name / "look.slang").write_text(LOOK)
            (scratch / name / "footage.json").write_text(json.dumps([blob.name, clip.stat().st_size, media]))
            np.save(scratch / name / "stills.npy", np.dstack([own.reshape(-1, W, 3), np.full((SHOWN * H, W, 1), 255, np.uint8)]).reshape(SHOWN, H, W, 4))
            placed[name] = bench.build(scratch / name)
        alike(lossless(placed["shader"], "shader"), own[4 + np.arange(16) // 2], "a shader reads the frame of its moment", .75, 8)
        large = Bench(scratch, bench.env, "preview", "640x360")
        boards = {steps: [lossless(placed[n], f"{n}-{steps}", "--shutter-steps", steps, of=large) for n in ("board", "still")] for steps in ("1", "8")}
        for steps, (video, still) in boards.items():
            alike(video, still, f"on a board that turns, {steps} moments a frame, as a still picture of each", .5, 8)
        picture("board", boards["1"][0][0], boards["8"][0][15])
        hold(np.abs(boards["1"][0][2:].astype(int) - boards["1"][0][:-2]).mean((1, 2, 3)).min() > 1 and
             np.abs(boards["1"][0].astype(int) - boards["8"][0]).max() > 20, "and it plays there, and blurs as it turns")

        # An author's own file.
        d = scratch / "own"
        d.mkdir()
        (d / "scene.py").write_text(OWN)
        (d / "palladion.json").write_text('{"format": "palladion.project/1", "project": "footage-check"}\n')
        out_of([tool("ffmpeg"), "-v", "error", *source, "-f", "lavfi", "-i", "sine=d=2:r=48000", "-map", "0:v", "-map", "1:a", "-vf",
                "transpose=cclock,select='not(eq(mod(n,7),3))',scale=out_color_matrix=bt709:out_range=tv,setparams=colorspace=bt709:"
                "color_primaries=bt709:color_trc=bt709:range=tv", "-fps_mode", "passthrough", "-c:v", "prores_ks", "-c:a", "pcm_s16le", d / "flat.mov"])
        out_of([tool("ffmpeg"), "-v", "error", "-display_rotation", "-90", "-i", d / "flat.mov", "-c", "copy", d / "phone.mov"])
        # Turned once it is RGB: a turned 4:2:2 has its colour halved downwards, which ffmpeg then places half a sample off.
        own = np.frombuffer(out_of([tool("ffmpeg"), "-v", "error", "-noautorotate", "-i", d / "phone.mov", "-map", "0:v:0", "-fps_mode", "passthrough",
                                    "-vf", "scale=in_color_matrix=bt709:in_range=tv:out_range=pc:flags=bilinear+accurate_rnd+full_chroma_int,"
                                    "format=rgb24,transpose=clock", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]).stdout, np.uint8).reshape(-1, H, W, 3)
        number = {k: i for i, k in enumerate(k for k in range(SHOWN) if k % 7 != 3)}
        hold(len(own) == len(number), f"the phone's file: {len(own)} frames, upright")
        seen = lossless(bench.build(d), "own")
        moments = [*range(30), *[30] * 15, *range(30, 45)]
        alike(seen[30:150:2], own[[number[k - (k % 7 == 3)] for k in moments]], "an author's own file is upright, at its own times", 1, 10)
        hold((seen[31:150:2] == seen[30:150:2]).all() and not np.ptp(seen[:30], (1, 2)).any() and not np.ptp(seen[182:], (1, 2)).any(), "and is there only while it is on screen")
        tone = np.frombuffer(out_of([tool("ffmpeg"), "-v", "error", "-i", scratch / "own.mkv", "-map", "0:a", "-f", "f32le", "-ac", "1", "-ar", "48000",
                                     "-"]).stdout, np.float32)
        loud = [float(np.sqrt(np.mean(tone[int(48000 * t):int(48000 * (t + .1))] ** 2))) for t in np.arange(0, 3.4, .1)]
        full = loud[10]
        level = [v / full for v in loud]
        measured["own sound"] = [round(v, 3) for v in level]
        hold(full > .01 and max(level[:5] + level[15:20] + level[30:]) < 1e-3 and all(abs(v - 1) < .02 for v in level[6:15] + level[21:25]) and
             all(abs(v - w) < .03 for v, w in zip(level[25:30], (.9, .7, .5, .3, .1), strict=True)),
             "its sound is heard while it plays, and falls as it fades")

        # Another take.
        keys = [f["render_key"] for f in json.loads((scratch / "full.mkv.json").read_text())["frames"]]
        raw.write_bytes(card(.3).tobytes())
        write_clip_scene(scratch / "again", scratch / "blobs", source, SHOWN // 30, FULL)
        lossless(bench.build(scratch / "again"), "again")
        after = [f["render_key"] for f in json.loads((scratch / "again.mkv.json").read_text())["frames"]]
        hold([k == n for k, n in zip(keys, after, strict=True)] == [not 30 <= f < 150 for f in range(300)],
             "another take changes the keys of the frames that show it, and no others")
        measured.update(wall_seconds=time.perf_counter() - t0, failed=failed)
        (a.out / "footage-check.json").write_text(json.dumps(measured, indent=2) + "\n")
    finally:
        for env in environments:
            subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(runtimes, ignore_errors=True)
    print("failed: " + "; ".join(failed) if failed else "footage-check: all held")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
