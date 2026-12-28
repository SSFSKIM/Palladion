"""C7's `film-check`: `palladion master` of a film, a list of packages (docs/doperpowers/specs/2026-12-22-film-of-shots-design.md).

- the lossless film's frames are those of its shots' own videos, cut where the film cuts them, byte for byte;
- so are those of two 3D scenes that share nothing of what a film joins of its shots (formulas' and rows' kernels, shaders of
  their authors' own: apart/scenes.py), in either order: a shot that found another's by its own number would draw it, or worse;
- a line runs on under the next shot, one starts under the shot before its picture, and music plays from inside its file:
  each on its sample; the captions say every word once, at its time in the film; the whole film is at one loudness;
- all its shots are one job of the frame loop: neither it nor its encoder stops at a cut;
- a shot that stands twice is drawn once; shots in another order, and one that is cut elsewhere, encode nothing that the
  store has; an edited shot leaves the others alone;
- two workers' chunks join to the same video;
- one shot that the frame loop refuses goes to the present renderer alone, and the video still joins (where the loop is
  the default);
- a scene's sound effects are on their samples: one begun before the cut to the picture it belongs to, and one that rings on
  over the next shot; one whose event is cut away, or lies after the scene's end, is not heard;
- a sound that goes round and follows a value of its scene is as loud as that at every frame, in the scene and over a film's
  cut; music goes round and follows its levels;
- music makes way for a recording that a scene says is speech, by what is missing, and the film's report says where and how far;
- a held video gets its names at the word, and without it, or once its input ends after the word, nothing is left;
- a passage between two shots is a part of its own, one worker's whole; the frames beside it are the shots' own, under the
  keys they have alone; each of its frames is the mix of two; an edit makes only the passages again that it changes; a
  generated clip's sound fades with its picture, and speech doesn't; one beside a shot that the loop refuses is refused with
  the reason;
- what a film cannot be is refused by the shot's name, and no file is left.

    python3 cpp/media/tests/film_check.py --out DIR [--preset preview] [--size 320x180]

Runs daemons of its own. Writes DIR/film-check.json. Exit 0 when everything holds.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np
from chunk_check import Bench, frame_md5, made
from master_check import BIN, FLICKS, RATE, ROOT, clips, lag, out_of, pcm, tool, write_clip_scene, write_scene

FRAME = FLICKS // 60

STRUCK = """import palladion as P
scene = P.Scene(fps=60)
grow = P.Create(P.Circle())
scene.wait(1)
scene.add_sound("hit.wav", at=.2)
scene.add_sound("hit.wav", -.25, at=grow)
scene.play(grow)
scene.add_sound("hit.wav", .4, gain=-6)
scene.wait(.6)
scene.add_sound("hit.wav", .01)
P.run(scene)
"""  # 156 frames; heard from 0.2 s, 0.75, 2.4, and one after the end

RAIN = """import palladion as P
scene = P.Scene(fps=60)
scene.add(P.Circle())
door = P.ValueTracker(0)
scene.add_sound("hit.wav", at=0, until=2.5, loop=True, gain=-40 + 40 * door.value, fade_out=.5)
scene.wait(.5)
scene.play(door.animate(run_time=1, rate_func=P.linear).set_value(1))
scene.wait(1.5)
P.run(scene)
"""  # 180 frames


SAID = """import palladion as P
scene = P.Scene(fps=60)
scene.add(P.Circle())
scene.add_sound("hit.wav", at=2, until=4, loop=True, speech=True)
scene.wait(7)
P.run(scene)
"""  # 420 frames


def rains(b: Bench, scratch: Path, film, shot, hold) -> None:
    """RAIN alone, and before another shot from its frame 30 on, under music that goes round."""
    (scratch / "rain").mkdir()
    (scratch / "rain/scene.py").write_text(RAIN)
    (scratch / "rain/palladion.json").write_text('{"format": "palladion.project/1", "project": "palladion-master-check"}\n')
    out_of([tool("ffmpeg"), "-v", "error", "-f", "lavfi", "-i", "anoisesrc=d=0.5:a=0.2:seed=3:r=48000", "-c:a", "pcm_s16le",
            scratch / "rain/hit.wav"])
    hit, package = pcm(scratch / "rain/hit.wav"), b.build(scratch / "rain")
    b.master(package, scratch / "rain.mkv", "--sink", "readback")
    at = np.arange(5 * RATE // 2)
    frames = 10 ** ((-40 + 40 * np.clip(np.arange(181) / 60 - .5, 0, 1)) / 20)
    want = hit[at % len(hit)] * np.interp(at, np.arange(181) * RATE / 60, frames) * np.clip((len(at) - at - .5) / (RATE / 2), 0, 1)
    sound = pcm(scratch / "rain.mkv")
    off = float(np.abs(sound[:len(at)] - want).max())
    hold(off < 1e-4 and not sound[len(at):].any() and len(sound) == 3 * RATE,
         f"a sound goes round without a seam, as loud as a value of the scene, and fades to where it is over (off by {off:.1e})")
    # The cut at frame 120 of the scene: the sound rings on over the next shot's picture until its own end, and music is
    # brought to the film's loudness, so it is told from the effect by what it leaves.
    digest = hashlib.sha256((scratch / "rain/hit.wav").read_bytes()).hexdigest()
    path = film("rain", [shot("rain", package, 0, 120), {**shot("rain", package, 60, 180), "name": "after"}],
                [{"name": "theme", "blob": digest, "start": 0, "end": 240, "offset": [0, 1], "gain_db": 0, "fade_in": 0, "fade_out": 0,
                  "loop": [1, 10], "gain": [[60, -100], [61, -6], [120, -6], [180, -26]]}])
    told, _, _ = b.master(path, scratch / "rain-film.mkv", "--sink", "readback", "--loudness", "-26")
    sound, by = pcm(scratch / "rain-film.mkv"), 10 ** (told["master"]["gain_db"] / 20)
    left = sound.copy()
    left[:len(at)] -= want * by  # its event is the scene's start, which the second shot does not show
    k = np.arange(len(sound))
    each, over = len(hit) - RATE // 10, RATE // 10
    here = k % each
    turn = (here + .5) / over * np.pi / 2
    cross = (here < over) & (k >= each)
    music = np.where(cross, hit[here] * np.sin(turn) + hit[np.minimum(here + each, len(hit) - 1)] * np.cos(turn), hit[here])
    db = np.interp(k, [f * RATE / 60 for f in (60, 61, 120, 180)], [-100, -6, -6, -26])
    off = float(np.abs(left - music * np.where(db > -100, 10 ** (db / 20), 0) * by).max())
    hold(off < 2e-3 and told["master"]["limited_db"] > -.01 and not np.abs(left[:RATE - 10]).max() > 1e-4,
         f"over a film's cut too; and music goes round, crossing, at its levels (off by {off:.1e})")

    # The speech and the music are one noise, as loud as each other: 12 LU are missing.
    (scratch / "rain/scene.py").write_text(SAID)
    said = b.build(scratch / "rain")
    theme = {"name": "theme", "blob": digest, "start": 0, "end": 420, "offset": [0, 1], "gain_db": 0, "fade_in": 0, "fade_out": 0,
             "loop": [0, 1]}
    ways = [b.master(film(name, [shot("said", said, 0, 420)], [{**theme, **under}]), scratch / f"{name}.mkv", "--sink", "readback")[0]["master"]
            for name, under in (("under", {"under_speech": 12}), ("beside", {}))]
    down = ways[0]["lowered"]
    after = pcm(scratch / "under.mkv")[6 * RATE + 100:] / 10 ** (ways[0]["gain_db"] / 20)
    whole = hit[(np.arange(len(after)) + 6 * RATE + 100) % len(hit)]
    hold(ways[1]["lowered"] == [] and len(down) == 1 and down[0]["name"] == 'music "theme"' and abs(down[0]["from"] - 2) < .01
         and abs(down[0]["to"] - 4) < .11 and abs(down[0]["lowered_db"] - 12) < .7 and float(np.abs(after - whole).max()) < 1e-3,
         f"music makes way for what a scene says is speech, and is back after it ({down})")


def package_hash(package: Path) -> str:
    sys.path.insert(0, str(ROOT / "python"))
    from palladion.ir.container import read
    return read(package.read_bytes()).package_hash.hex()


SHEET = """import json, sys
from fractions import Fraction
from pathlib import Path
root, out, preset, size, parts = sys.argv[1:]
sys.path.insert(0, root)
from palladion.runner import Mixed, Runner
def part(p):
    if len(p) == 1:
        return Path(p[0][0]), p[0][1], [p[0][2]], [p[0][3]]
    return Mixed((Path(p[0][0]), *p[0][1:3]), (Path(p[1][0]), *p[1][1:3]), Fraction(1, 2)), p[0][3] + " > " + p[1][3]
r = Runner(out=Path(out).parent, stem="sheet", project=Path(out).parent)
r.sheet_of_parts([part(p) for p in json.loads(parts)], Path(out), preset, tuple(map(int, size.split("x"))))
print(json.dumps(r.report["jobs"][-1]))
"""


def pixels(video: Path, size: str) -> np.ndarray:
    """Its frames, 8 bits a channel, as [frame, y, x, rgb]: the middle of larger ones, for the host's memory."""
    w, h = map(min, map(int, size.split("x")), (1920, 1080))
    raw = out_of([tool("ffmpeg"), "-v", "error", "-i", video, "-map", "0:v:0", "-vf", f"crop={w}:{h}", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]).stdout
    return np.frombuffer(raw, np.uint8).reshape(-1, h, w, 3)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--preset", default="preview")
    ap.add_argument("--size", default="320x180")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="pld-film-"))
    runtime = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache"),
           "PALLADION_DAEMON": str(BIN / "palladiond")}
    b = Bench(scratch, env, a.preset, a.size)
    failed: list[str] = []
    measured: dict = {}

    def hold(ok: bool, what: str) -> None:
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failed.append(what)

    def shot(name: str, package: Path, first: int, end: int) -> dict:
        digest = package_hash(package)
        return {"name": name, "package": os.path.relpath(package, scratch), "package_hash": digest, "first": first, "end": end}

    def film(name: str, shots: list[dict], music: list[dict] = (), passages: list[dict] = (), **more) -> Path:
        path = scratch / f"{name}.film.json"
        path.write_text(json.dumps({"format": "palladion.film/2", "rate": [60, 1], "shots": shots, "passages": list(passages),
                                    "music": list(music), **more}))
        return path

    try:
        # Two narrated scenes, each one take from its first frame on, and two silent ones.
        packages, lengths, spoken = {}, {}, {}
        for i, name in enumerate(("seams", "area")):
            write_scene(scratch / name, 2)
            plan = json.loads((scratch / name / "plan.json").read_text())
            (scratch / name / "plan.json").write_text(json.dumps([plan[i]]))
            if i:
                shutil.copy(scratch / name / "scene.lock/assets/narr/s01.json", scratch / name / "scene.lock/assets/narr/s00.json")
            packages[name] = b.build(scratch / name)
            lengths[name], _, spoken[name] = clips(packages[name])
        packages["quiet"], lengths["quiet"] = b.beats("quiet", [(1, 200), (2, 90), (3, 130)]), 420
        packages["dense"], lengths["dense"] = b.beats("dense", [(n, 9) for n in range(10, 60)]), 450
        seams = shot("question", packages["seams"], 0, lengths["seams"] - 150)  # the take ends 21 frames before its scene
        quiet = shot("quiet", packages["quiet"], 30, 420)
        area = shot("area", packages["area"], 90, lengths["area"])
        dense = shot("dense", packages["dense"], 0, 450)
        shots = [seams, quiet, area, dense, {**quiet, "name": "quiet-2"}]
        starts = np.cumsum([0] + [s["end"] - s["first"] for s in shots]).tolist()
        total = starts[-1]

        # Music: noise of its own at every sample, so that where it plays from can be told.
        noise = scratch / "noise.wav"
        out_of([tool("ffmpeg"), "-v", "error", "-f", "lavfi", "-i", "anoisesrc=d=20:a=0.5:seed=9:r=48000", "-c:a", "pcm_s16le", noise])
        store = Path(out_of([BIN / "palladion", "blob-root"], env=env).stdout.decode().strip())
        env["PALLADION_BLOB_ROOT"] = str(scratch / "blobs")
        digest = hashlib.sha256(noise.read_bytes()).hexdigest()
        for d in {digest} | {c[1] for s in spoken.values() for c in s}:
            at = scratch / "blobs/sha256" / d[:2] / d
            at.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(noise if d == digest else store / "sha256" / d[:2] / d, at)
        tune = {"name": "theme", "blob": digest, "start": starts[3] + 60, "end": starts[3] + 400, "offset": [7, 2],
                "gain_db": -6.0, "fade_in": 30, "fade_out": 60}

        whole = film("whole", shots, [tune])
        video = scratch / "whole.mkv"
        result, listing, _ = b.master(whole, video, "--sink", "readback")
        measured["whole"], whole_by = result, result["encode"]["renderer"]
        own = {}
        for name in packages:
            b.master(packages[name], scratch / f"{name}.mkv", "--sink", "readback")
            own[name] = frame_md5(scratch / f"{name}.mkv")
        named = {"question": "seams", "quiet-2": "quiet"}
        want = [h for s in shots for h in own[named.get(s["name"], s["name"])][s["first"]:s["end"]]]
        hold(len(want) == total and frame_md5(video) == want and [f["frame"] for f in listing["frames"]] == list(range(total)),
             f"{len(shots)} shots, {total} frames: each its own video's, byte for byte ({result['encode']['renderer']})")
        if whole_by == "loop":
            hold(result["encode"]["jobs"] == 1, f"the frame loop draws all its shots in {result['encode']['jobs']} job")
        hold([(s["name"], s["at"], s["first"], s["end"]) for s in listing["shots"]] ==
             [(s["name"], x, s["first"], s["end"]) for s, x in zip(shots, starts, strict=False)] and
             all(any(c["first"] == x for c in listing["chunks"]) for x in starts[:-1]),
             "the list names the shots, and each starts a chunk")
        by_first = {s["name"]: [c["key"] for c in listing["chunks"] if x <= c["first"] < x + s["end"] - s["first"]]
                    for s, x in zip(shots, starts, strict=False)}
        hold(by_first["quiet"] == by_first["quiet-2"] and not any(c["made"] for c in listing["chunks"] if c["first"] >= starts[4]),
             "a shot that stands twice has the same chunks, drawn once")

        sound = pcm(video)
        clock = {"seams": starts[0], "area": starts[2] - 90}
        lags = []
        for name in clock:
            for start, d, _, _ in spoken[name]:
                lags.append(lag(sound, pcm(scratch / "blobs/sha256" / d[:2] / d), round((start + clock[name] * FRAME) * RATE / FLICKS)))
        theme, begun = pcm(noise), (starts[3] + 60) * RATE // 60
        near = sound[begun + RATE - 500:begun + 2 * RATE + 500]
        off = int(np.argmax(np.correlate(near, theme[int(4.5 * RATE):int(5.5 * RATE)], "valid"))) - 500
        hold(all(abs(x) <= 1 for x in lags) and abs(off) <= 1,
             f"speech over the cut after it, and before its own picture, off by {lags} samples; music from 3.5 s into its file, by {off}")
        body = lambda s, e: float(np.sqrt(np.mean(sound[round(s * RATE):round(e * RATE)] ** 2)))  # noqa: E731
        t = (starts[3] + 60) / 60
        hold(body(t + 0.02, t + 0.1) < 0.4 * body(t + 1, t + 3) > body(t + 5.55, t + 5.65) and body(t + 5.7, t + 6.2) < 1e-4,
             "the music fades in and out, and is over at its end")
        meter = out_of([tool("ffmpeg"), "-hide_banner", "-nostats", "-i", video, "-map", "0:a:0", "-af",
                        "ebur128=framelog=quiet", "-f", "null", "-"]).stderr.decode()
        loud = float(re.findall(r"I:\s*(-?[\d.]+) LUFS", meter)[-1])
        hold(abs(loud + 14) <= 0.5, f"{loud} LUFS over the film")
        text = Path(f"{video}.vtt").read_text()
        cues = re.findall(r"(\d\d):(\d\d):(\d\d)\.(\d{3}) --> [^\n]*\n((?:.+\n)+)", text)
        words = [(start + clock[n] * FRAME + t0, line[c0:c1]) for n in clock for start, _, ws, line in spoken[n] for c0, c1, t0, _ in ws]
        k, worst = 0, 0.0
        for h, m, s, ms, lines in cues:
            worst = max(worst, abs(int(h) * 3600 + int(m) * 60 + int(s) + int(ms) / 1000 - words[k][0] / FLICKS))
            k += len(lines.split())
        hold([w for *_, lines in cues for w in lines.split()] == [w for _, w in words] and worst <= 0.00051,
             f"{len(cues)} captions say the {len(words)} words in order, each at its time in the film")

        # Lists that a film joins of what its shots bring, where the shots have nothing in common. By a master's preset: a
        # preview's formulas have no kernels of their own.
        apart, theirs, bench = {}, {}, Bench(scratch, env, "master-1080p", a.size)
        for name in ("one", "other"):
            to = scratch / "apart" / name
            out_of([sys.executable, ROOT / "cpp/media/tests/apart/scenes.py", name, "--build", "--out", to],
                   env={**env, "PYTHONPATH": str(ROOT / "python")})
            apart[name] = to / "scenes.pldn"
            bench.master(apart[name], scratch / f"{name}.mkv", "--sink", "readback")
            theirs[name] = frame_md5(scratch / f"{name}.mkv")
        length = len(theirs["one"])
        for name, parts in {"apart": [("one", 0, length), ("other", 0, length), ("one", 3, 9), ("other", 6, length)],
                            "turned": [("other", 0, length), ("one", 0, length)]}.items():
            path = film(name, [shot(f"{n}-{i}", apart[n], x, y) for i, (n, x, y) in enumerate(parts)])
            told, _, _ = bench.master(path, scratch / f"{name}.mkv", "--sink", "readback", "--no-cache")  # drawn, not the parts it has
            got, want = frame_md5(scratch / f"{name}.mkv"), [h for n, x, y in parts for h in theirs[n][x:y]]
            hold(got == want and len(set(want)) > length and told["encode"]["rendered"] == len(want),
                 f"shots of nothing in common, {[n for n, *_ in parts]}: each draws its own ({told['encode']['renderer']}, {told['encode']['rendered']} drawn; "
                 f"{sum(g != w for g, w in zip(got, want, strict=False))} of {len(want)} frames differ)")

        # The finished video, and what later films of the same shots cost.
        first, before, _ = b.master(whole, scratch / "whole.mp4")
        moved, after, _ = b.master(film("moved", [dense, seams, quiet, area]), scratch / "moved.mp4")
        hold(not made(after) and moved["encode"]["rendered"] == 0 and len(frame_md5(scratch / "moved.mp4")) == total - 390,
             f"the shots in another order, one of them once: {len(after['chunks'])} chunks, none encoded")
        cut, after, _ = b.master(film("cut", [dense | {"end": 330}, seams, quiet, area]), scratch / "cut.mp4")
        hold(all(c["first"] < 330 for c in made(after)) and len(made(after)) <= 2,
             f"a shot cut 2 s earlier: {len(made(after))} chunks encoded, its own last")
        edited = shot("dense", b.beats("edited", [(n, 9) for n in range(10, 59)] + [(99, 9)]), 0, 450)
        edit, after, _ = b.master(film("edit", [seams, quiet, area, edited]), scratch / "edit.mp4")
        hold(made(after) and all(c["first"] >= starts[3] for c in made(after)) and len(made(after)) <= 2,
             f"the last shot edited: {len(made(after))} of {len(after['chunks'])} chunks encoded, its own")
        measured.update(finished=first["encode"], moved=moved["encode"], cut=cut["encode"], edit=edit["encode"])

        # Held: the files have their names at the word alone, and a refusal leaves nothing of the run.
        def held(word: bytes | None, wait_for: str | float, *more: str, stay: bool = True) -> tuple[int, list, float, bytes]:
            out = scratch / "held"
            shutil.rmtree(out, ignore_errors=True)
            out.mkdir()
            p = subprocess.Popen([*map(str, b.command(whole, out / "held.mp4")), "--hold", *more], env=env, stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            end = time.monotonic() + 120
            if isinstance(wait_for, float):
                time.sleep(wait_for)
            while isinstance(wait_for, str) and not list(out.glob(wait_for)) and p.poll() is None and time.monotonic() < end:
                time.sleep(.01)
            named, t0 = (out / "held.mp4").exists(), time.monotonic()
            if word:
                p.stdin.write(word)
                p.stdin.flush()
            if word and stay:  # its input stays open
                p.wait(120)
            said, _ = p.communicate()
            return p.returncode, [named, *sorted(f.name for f in out.iterdir())], time.monotonic() - t0, said

        code, left, _, said = held(b"publish\n", ".held.*.vtt")
        hold(code == 0 and left == [False, "held.mp4", "held.mp4.json", "held.vtt"] and "held_seconds" in json.loads(said)["master"]
             and frame_md5(scratch / "held/held.mp4") == frame_md5(scratch / "whole.mp4"), f"a held video gets its names at the word: {left}")
        early = [held(None, wait, "--no-cache") for wait in (*(i / 100 for i in range(40)), *[".palladion-work/*/lock"] * 10)]
        early += [held(b"publish\n", ".palladion-work/*/lock", "--no-cache", stay=False) for _ in range(10)]
        late = held(b"no\n", ".held.*.vtt")
        hold(all(code and left == [False] and took < 5 for code, left, took, _ in [*early, late]),
             f"without the word, or without an input that stays, nothing is left: at {len(early)} moments before the end and "
             f"with all made: {[e[:3] for e in [*early, late] if not e[0] or len(e[1]) > 1 or e[2] >= 5]}")

        # Workers over the film's frames.
        dirs, ranges, told = [], [(0, starts[1] + 100), (starts[1] + 100, total)], []
        for i, (x, y) in enumerate(ranges):
            dirs += ["--chunks", str(scratch / f"worker{i}")]
            p = out_of([BIN / "palladion", "chunks", whole, "--preset", a.preset, "--size", a.size, "--no-cache", "--frame-range",
                        f"{x}:{y}", "--out", scratch / f"worker{i}"], env=env)
            told.append(json.loads(p.stdout))
        joined, theirs, _ = b.master(whole, scratch / "joined.mp4", "--no-cache", *dirs)
        hold(joined["encode"]["chunks_made"] == 0 and joined["encode"]["rendered"] == 0 and
             [(c["first"], c["key"]) for c in theirs["chunks"]] == [(c["first"], c["key"]) for c in before["chunks"]] and
             sum(x["frames"] for x in told) == total,
             f"two workers, cut inside a shot, made {[x['chunks'] for x in told]} chunks; their film draws nothing")

        # A daemon whose loop has room for a frame of shapes and not for one of a lit surface: that shot alone goes to the
        # present renderer, and its chunks join with the loop's, in the 10 bits of a finished video too. On a Mac, where that
        # renderer's streams have 8, the whole film is made again with 8.
        if whole_by == "loop" and "PALLADION_FRAME_PATH" not in os.environ:
            # Lit by a lamp that casts nothing, and without what the scene would add of itself, the light from all round and a
            # film's finish: shadows are the loop's alone where the device traces rays, and a finish is everywhere.
            (scratch / "curved").mkdir()
            script = (ROOT / "examples/expr_surface/scene.py").read_text()
            alone = script
            for said, instead in ((", Mobject(sky))", ")"), ("Scene(fps=60)", "Scene(fps=60, fill_light=0)"),
                                  ("\nscene.timeline = ", "\nscene.camera.set(finish=None)\nscene.timeline = ")):
                hold(alone.count(said) == 1, f"the lit shot says {said.strip()!r} once")
                alone = alone.replace(said, instead)
            hold("casts_shadows=False" in alone, "the lit shot has no light that casts")
            (scratch / "curved/scene.py").write_text(alone)
            out_of([sys.executable, scratch / "curved/scene.py", "--build", "--out", scratch / "curved"], env={**env, "PYTHONPATH": str(ROOT / "python")})
            curved = shot("curved", scratch / "curved/scene.pldn", 0, 60)
            path, mixed = film("mixed", [quiet, curved, dense]), scratch / "mixed.mp4"
            tight = env | {"PALLADION_RUNTIME_DIR": str(runtime / "tight"), "PALLADION_CACHE_DIR": str(scratch / "tight")}
            (runtime / "tight").mkdir(mode=0o700)
            for preset, bits in (("preview", 8), ("master-1080p", 8 if sys.platform == "darwin" else 10)):
                tried, bench = [], Bench(scratch, env, preset, "1280x720")
                for mb in (8, 12, 16, 20, 24, 28, 32, 40, 48, 64, 96):
                    shutil.rmtree(scratch / "tight", ignore_errors=True)
                    tight["PALLADION_LOOP_FRAMES_MB"] = str(mb)
                    try:
                        told, theirs, _ = bench.master(path, mixed, env=tight)
                    finally:
                        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=tight, capture_output=True)
                    drawn = [s["renderer"] for s in theirs["shots"]]
                    tried.append((mb, drawn))
                    if drawn == ["loop", "present", "loop"]:
                        break
                parts = [next((scratch / "tight/chunks" / c["render_epoch"][:16] / c["key"]).glob("stream.*")) for c in theirs["chunks"]]
                has = out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=pix_fmt",
                              "-of", "csv=p=0", mixed]).stdout.decode().strip()
                hold(drawn == ["loop", "present", "loop"] and theirs["shots"][1]["loop_refused"] and
                     len({c["render_epoch"] for c in theirs["chunks"]}) == 2 and
                     frame_md5(mixed) == [h for f in parts for h in frame_md5(f)] and
                     told["encode"]["bits"] == bits and told["encode"]["jobs"] <= (4 if bits == 10 or preset == "preview" else 6) and has == {8: "yuv420p", 10: "yuv420p10le"}[bits],
                     f"in {mb} MB the loop refuses the shot between two others: drawn by {drawn} in {told['encode']['jobs']} jobs, in {bits} bits, and the video "
                     "is its chunks" + ("" if drawn[1] != drawn[0] else f" {tried}"))
                if drawn != ["loop", "present", "loop"]:
                    continue
                # Beside a passage nobody else may draw it: refused, with the reason, whether the loop says so at once or as it draws.
                shutil.rmtree(scratch / "tight", ignore_errors=True)
                no = scratch / "no-mixed.mp4"
                try:
                    p = subprocess.run(bench.command(film("no-mixed", [dense, quiet, curved], passages=[
                        {"after": 1, "kind": "dissolve", "frames": 20}]), no), env=tight, capture_output=True, text=True)
                finally:
                    subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=tight, capture_output=True)
                hold(p.returncode == 1 and 'the dissolve from "quiet" to "curved"' in p.stderr and not no.exists() and
                     ('the present renderer draws shot "curved": the frame loop refuses it' in p.stderr or
                      '"curved" cannot be made: the frame loop refuses it' in p.stderr),
                     f"with a dissolve into that shot the film is refused: {p.stderr.strip().splitlines()[-1][:300]}")
                # And one elsewhere in the film leaves that shot to the present renderer, on the film's sheet too.
                around = film("around", [dense, quiet, curved], passages=[{"after": 0, "kind": "dissolve", "frames": 20}])
                cells = [[str(scratch / x["package"]), x["package_hash"], 50, x["name"]] for x in (dense, quiet, curved)]
                for more in (18, 22, 24, 28, 32, 40, 48, 64):  # room for two pictures and their mix, and not for that shot
                    shutil.rmtree(scratch / "tight", ignore_errors=True)
                    tight["PALLADION_LOOP_FRAMES_MB"] = str(more)
                    try:
                        p = subprocess.run(bench.command(around, mixed), env=tight, capture_output=True, text=True)
                        drawn = [s["renderer"] for s in json.loads(Path(f"{mixed}.json").read_text())["shots"]] if p.returncode == 0 else p.stderr[-300:]
                        s = subprocess.run([sys.executable, "-c", SHEET, ROOT / "python", scratch / "around.png", preset, "1280x720",
                                            json.dumps([cells[:1], cells[:2], cells[1:2], cells[2:]])], env=tight, capture_output=True, text=True)
                    finally:
                        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=tight, capture_output=True)
                    sheet = json.loads(s.stdout) if s.returncode == 0 else {}
                    if p.returncode == 0 and (sheet or drawn[2] == "loop"):
                        break
                hold(drawn == ["loop", "loop", "present"] and sheet.get("ok") and sheet["renderer"] == "both",
                     f"with one elsewhere, in {more} MB, the shots are drawn by {drawn}, and the sheet by {sheet.get('renderer') or s.stderr[-300:]}")

        # Sound effects, each a second of noise of its own, over shots that are silent.
        (scratch / "struck").mkdir()
        (scratch / "struck/scene.py").write_text(STRUCK)
        (scratch / "struck/palladion.json").write_text('{"format": "palladion.project/1", "project": "palladion-master-check"}\n')
        out_of([tool("ffmpeg"), "-v", "error", "-f", "lavfi", "-i", "anoisesrc=d=0.5:a=0.2:seed=3:r=48000", "-c:a", "pcm_s16le",
                scratch / "struck/hit.wav"])
        hit = pcm(scratch / "struck/hit.wav")
        struck = b.build(scratch / "struck")

        def heard(video: Path, at: list[tuple[int, float]]) -> float:
            """The largest difference from nothing but `hit` at those samples, at those gains."""
            sound = pcm(video)
            want = np.zeros(len(sound) + len(hit), np.float32)
            for start, gain in at:
                want[start:start + len(hit)] += hit * gain
            return float(np.abs(sound - want[:len(sound)]).max())

        told, _, warned = b.master(struck, scratch / "struck.mkv", "--sink", "readback")
        half = 10 ** (-6 / 20)
        off = heard(scratch / "struck.mkv", [(9600, 1), (36000, 1), (115200, half)])
        hold(off < 1e-4 and told["master"]["sounds"] == 3 and told["encode"]["frames"] == 156 and "it is not heard" in warned,
             f"a scene's sound effects, on their samples (off by {off:.1e}); one after its end is named, and adds no frame")
        rains(b, scratch, film, shot, hold)
        path = film("struck", [quiet, shot("struck", struck, 60, 150), quiet | {"name": "quiet-2"}])
        b.master(path, scratch / "struck-film.mkv", "--sink", "readback")
        cut = 390 * RATE // 60
        off = heard(scratch / "struck-film.mkv", [(cut - RATE // 4, 1), (cut + 84 * RATE // 60, half)])
        hold(off < 1e-4, f"one is heard before the cut to its picture, one rings on after it, and one is cut away (off by {off:.1e})")
        path = film("before", [shot("struck", struck, 0, 59), quiet])
        b.master(path, scratch / "before.mkv", "--sink", "readback")
        off = heard(scratch / "before.mkv", [(9600, 1)])
        hold(off < 1e-4, f"one that would begin before the cut goes with its event, which is after it (off by {off:.1e})")

        # Passages. The shots are silent, so that what the pictures do is all there is.
        dissolve = lambda after, n: {"after": after, "kind": "dissolve", "frames": n}  # noqa: E731
        fade = lambda after, *n: {"after": after, "kind": "through", "color": "#204080", "frames": n}  # noqa: E731
        four = [quiet, dense, quiet | {"name": "quiet-2"}]
        between = [fade(-1, 0, 40), dissolve(0, 30), fade(1, 25, 20), fade(2, 50, 0)]
        faded, out = film("faded", four, passages=between), scratch / "faded.mkv"
        kept = lambda: {p.name for p in b.store().glob("*/*")}  # noqa: E731
        had = kept()
        _, listing, _ = b.master(faded, out, "--sink", "readback")
        # Where each shot starts, and the frames of its own scene that it shows alone.
        at, length = [0, 360, 810], 1200
        alone = [(quiet, 40, 360, 30), (dense, 390, 785, 0), (four[2], 830, 1150, 30)]  # from, to, the scene's frame at `at`
        passages = [(0, 40), (360, 30), (785, 45), (1150, 50)]
        hold([(s["name"], s["at"]) for s in listing["shots"]] == [(s["name"], x) for s, x in zip(four, at, strict=True)] and
             [(x["shots"], x["kind"], x["at"], x["frames"]) for x in listing["passages"]] ==
             [(names, kind, *x) for names, kind, x in zip([["quiet"], ["quiet", "dense"], ["dense", "quiet-2"], ["quiet-2"]],
                                                          ["through", "dissolve", "through", "through"], passages, strict=True)] and
             [f["frame"] for f in listing["frames"]] == list(range(length)) and
             {x for x, _ in passages} | {x for _, x, _, _ in alone} <= {c["first"] for c in listing["chunks"]},
             f"{length} frames: the list has the shots, the passages by both shots' names, and each starts a chunk")
        got, keys = frame_md5(out), [f["render_key"] for f in listing["frames"]]
        lists = {n: [f["render_key"] for f in json.loads((scratch / f"{n}.mkv.json").read_text())["frames"]] for n in ("quiet", "dense")}
        same = True
        for (s, x, y, first), begins in zip(alone, at, strict=True):
            n = named.get(s["name"], s["name"])
            f = first + x - begins
            same &= got[x:y] == own[n][f:f + y - x] and keys[x:y] == lists[n][f:f + y - x]
        hold(same, "beside the passages the shots' frames are their own, byte for byte, under the keys they have alone")

        seen, pic = pixels(out, a.size), {n: pixels(scratch / f"{n}.mkv", a.size) for n in ("quiet", "dense")}
        colour, worst = np.array([0x20, 0x40, 0x80], np.float64), 0.0
        for x, first, over, weight in [
                *((k, pic["quiet"][30 + k], None, (40 - k) / 40) for k in range(40)),
                *((360 + k, pic["quiet"][390 + k], pic["dense"][k], (k + 1) / 31) for k in range(30)),
                *((785 + k, pic["dense"][425 + k], None, (k + 1) / 25) for k in range(25)),
                *((810 + k, pic["quiet"][30 + k], None, (20 - k) / 21) for k in range(20)),
                *((1150 + k, pic["quiet"][370 + k], None, (k + 1) / 50) for k in range(50))]:
            want = first * (1 - weight) + (colour if over is None else over) * weight
            worst = max(worst, float(np.abs(seen[x] - want).max()))
        hold(worst <= 2, f"each frame of a passage is the mix of its two, in encoded values: off by {worst:.2f} of 255 at most")

        mp4 = lambda name, shots, passages: b.master(film(name, shots, passages=passages), scratch / f"{name}.mp4")  # noqa: E731
        _, before, _ = mp4("faded", four, between)
        told, plain, _ = mp4("plain", four, [])
        hold(all(c["key"] in had for c in plain["chunks"]) and told["encode"]["rendered"] == 0,
             "the same shots with cuts are the parts there were")
        _, again, _ = mp4("again", [quiet, edited | {"name": "dense"}, four[2]], between)
        hold(made(again) and all(785 - 360 <= c["first"] < 830 for c in made(again)) and any(c["first"] == 785 for c in made(again)),
             f"an edit to the end of a shot makes the passage there again, and not the one at its start: {[c['first'] for c in made(again)]}")
        _, shorter, _ = mp4("shorter", four, [between[0], dissolve(0, 12), *between[2:]])
        hold(made(shorter) and all(c["first"] < 785 + 18 for c in made(shorter)), "a shorter dissolve leaves what is past it alone")

        dirs, told = [], []
        for i, (x, y) in enumerate([(0, 372), (372, 800), (800, 1160), (1160, length)]):  # each within a passage
            dirs += ["--chunks", str(scratch / f"half{i}")]
            p = out_of([BIN / "palladion", "chunks", faded, "--preset", a.preset, "--size", a.size, "--no-cache", "--frame-range",
                        f"{x}:{y}", "--out", scratch / f"half{i}"], env=env)
            told.append(json.loads(p.stdout))
        joined, theirs, _ = b.master(faded, scratch / "halves.mp4", "--no-cache", *dirs)
        hold(joined["encode"]["chunks_made"] == 0 and [(c["first"], c["key"]) for c in theirs["chunks"]] ==
             [(c["first"], c["key"]) for c in before["chunks"]] and sum(x["frames"] for x in told) == length and
             told[0]["frames"] == 390 and told[3]["frames"] == 0,
             f"workers cut inside a passage: the one with its first frame makes it whole: {[x['frames'] for x in told]}")

        # A clip's sound of its own, two seconds of noise from 1.5 s on, is part of its picture.
        take = pcm(write_clip_scene(scratch / "clip", scratch / "blobs"))[:2 * RATE]
        clip = shot("clip", b.build(scratch / "clip"), 0, 180)  # cut at 3 s
        heard = {}
        for name, passages in (("clip-cut", []), ("clip-faded", [dissolve(0, 60)])):
            b.master(film(name, [clip, quiet], passages=passages), scratch / f"{name}.mkv", "--sink", "readback")
            heard[name] = pcm(scratch / f"{name}.mkv")[:3 * RATE]
        level = lambda name, x: float(np.sqrt(np.mean(heard[name][round(x * RATE):round((x + .1) * RATE)] ** 2)))  # noqa: E731
        scale = level("clip-faded", 1.6) / level("clip-cut", 1.6)  # the film's loudness is worked out from what is left
        ratios = [level("clip-faded", x) / level("clip-cut", x) / scale for x in (2.2, 2.45, 2.7, 2.85)]
        hold(len(take) == 2 * RATE and np.abs(np.array(ratios) - [.75, .5, .25, .1]).max() < 0.02,
             f"a generated clip's sound falls with its picture under a dissolve: {[round(x, 3) for x in ratios]}")

        # What a film cannot be.
        def refused(name: str, says: list[str], shots: list[dict], music: list[dict] = (), env: dict = env, **more) -> None:
            out = scratch / "no.mp4"
            p = subprocess.run(b.command(film("no", shots, music, **more), out), env=env, capture_output=True, text=True)
            hold(p.returncode == 1 and all(s in p.stderr for s in says) and not out.exists(),
                 f"{name}: refused, {p.stderr.strip().splitlines()[-1][:230] if p.stderr.strip() else p.returncode}")

        refused("two lines at once", ['shot "area"', 'shot "question"'], [seams | {"end": 600}, area])
        under = [shot("question", packages["seams"], 0, lengths["seams"]), shot("area", packages["area"], 0, lengths["area"])]
        refused("two lines under a dissolve", ['shot "area"', 'shot "question"', "until= and picture_from=", "a shorter dissolve"],
                under, passages=[dissolve(0, 60)])
        refused("a dissolve as long as its shot", ['"dense" shows 450 frames', "its passages take 450"], [dense, quiet], passages=[dissolve(0, 450)])
        refused("two passages at one place", ["passage 2", "the same place"], [quiet, dense], passages=[dissolve(0, 9), fade(0, 9, 9)])
        if "PALLADION_FRAME_PATH" not in os.environ:
            refused("a passage and the present renderer", ['the dissolve from "quiet" to "dense" cannot be made', 'draws shot "quiet"', "PALLADION_FRAME_PATH=present asks for it"],
                    [quiet, dense], passages=[dissolve(0, 30)], env=env | {"PALLADION_FRAME_PATH": "present"})
        refused("speech before the film", ['shot "area"', "before the film"], [area])
        refused("speech past the film's end", ['shot "question"', "the film ends"], [quiet, seams | {"end": 600}])
        refused("a cut past the scene's end", ['shot "quiet"', "420"], [quiet | {"end": 421}])
        refused("another rate", ['shot "quiet"', "30/1"], [quiet], rate=[30, 1])
        refused("another package", ['shot "quiet"', "PACKAGE_CHANGED"], [quiet | {"package_hash": "ab" * 32}])
        refused("two shots of one name", ['"quiet"', "another shot"], [quiet, quiet])
        refused("a field of a later engine", ['"wipe"'], [quiet | {"wipe": 3}])
        refused("another format", ["palladion.film/1"], [quiet], format="palladion.film/1")
        refused("music that is not there", ['music "theme"', "blob store"], [quiet], [tune | {"start": 0, "end": 100, "blob": "ab" * 32}])
        refused("music from after its file's end", ['music "theme"', "20 s", "past the end"], [quiet],
                [tune | {"start": 0, "end": 100, "offset": [20, 1]}])
        over = film("over", [quiet], [tune | {"start": 60, "end": 390, "offset": [18, 1]}])
        says = [(result["master"]["sound_kept"], 'music "theme" is over at 3 s of the film, and its place in it ends at 6.5 s' in warned)
                for result, _, warned in (b.master(over, scratch / "over.mp4") for _ in range(2))]
        hold(says == [(False, True), (True, True)], "music that is over before its place is: said each time, by a sound that was kept too")
        (a.out / "film-check.json").write_text(json.dumps({**measured, "failed": failed}, indent=2) + "\n")
    finally:
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(runtime, ignore_errors=True)
    print("failed: " + "; ".join(failed) if failed else "film-check: all held")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
