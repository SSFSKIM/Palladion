"""C7's `master-check`: a finished narrated video, made as an author makes one and read back.

Builds a 60 fps scene whose narration is the repository's two locked takes in turn (nothing is synthesized), runs
`scene.py --encode`, and holds the delivered files to what the package says:
- the picture: every frame, HEVC as `hvc1`, at the package's rate; the sound: 48 kHz stereo, exactly as long;
- each take: a passage from its middle found in the decoded sound within one sample of the clip's solved start;
- the loudness: -14 LUFS within 1, true peak at most -0.5 dBTP after the codec;
- the captions: every spoken word once and in order, each caption at its first word's time;
- `palladion master` alone, with no Python on the path, gives the same captions and as many frames;
- a master killed while it joins leaves the previous video and captions as they were, and nothing writes them later;
- the lossless video of a changed package has its own captions, and the finished video keeps its own;
- a word spoken a little later, and nothing else, makes another package: refused where the caller asked for the old one,
  and mastered with the captions moved;
- a generated clip's own sound, and nothing past its picture's end, stands at the clip's solved start.

    python3 cpp/media/tests/master_check.py --out DIR [--minutes 8.2] [--preset preview] [--size 640x360]

Runs a daemon of its own. Writes DIR/master-check.json (what was measured, times included); the videos stay in a
scratch directory. Exit 0 when everything holds.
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

ROOT = Path(__file__).resolve().parents[3]
BIN = ROOT / "build" / "release" / "bin"
TAKES = [ROOT / "examples/foundation_seams/scene.lock/assets/narr/seams.json",
         ROOT / "examples/circle_area/scene.lock/assets/narr/area.json"]
FLICKS, RATE = 705_600_000, 48_000

SCENE = '''
import json, sys
from pathlib import Path
import palladion as P

plan = json.loads(Path(__file__).with_name("plan.json").read_text())
s = P.Scene(fps=60)
beats = []
for i, spec in enumerate(plan):
    spec = dict(spec)
    n = s.narrate(f"narr/s{i:02d}", spec.pop("text"), key=f"part {i}", **spec)
    square = P.Square(side_length=1 + i % 3, color=P.BLUE if i % 2 else P.YELLOW, key=f"square{i}")
    beats += [P.Parallel(n, P.Sequential(P.Create(square, run_time=2.0), P.FadeOut(square, run_time=1.0))),
              P.Wait(0.35)]
s.timeline = P.Sequential(*beats)
if __name__ == "__main__":
    P.run(s)
'''

CLIP_SCENE = '''
import palladion as P

s = P.Scene(fps=60)
s.timeline = P.Sequential(P.Wait(1.5), s.video("gen/clip", "a test card", duration_s=2, audio=True), P.Wait(1.0))
if __name__ == "__main__":
    P.run(s)
'''


LOOP = os.environ.get("PALLADION_FRAME_PATH") == "loop"  # a daemon with the frame loop alone (C12), which makes videos only


def pictures_env(env: dict[str, str]) -> dict[str, str]:
    """`env` for the commands that make pictures one by one: the present renderer's daemon, the only one that has them."""
    return {k: v for k, v in env.items() if k != "PALLADION_FRAME_PATH"}


def tool(name: str) -> str:
    install = os.environ.get("PALLADION_INSTALL")
    return str(Path(install) / "bin" / name) if install else name


def out_of(cmd, **kw) -> subprocess.CompletedProcess:
    p = subprocess.run([str(c) for c in cmd], capture_output=True, **kw)
    if p.returncode:
        sys.exit(f"{cmd[0]} failed ({p.returncode}): {p.stderr[-3000:]!r}")
    return p


def pcm(file) -> np.ndarray:
    return np.frombuffer(out_of([tool("ffmpeg"), "-v", "error", "-i", file, "-map", "0:a:0", "-af", "pan=mono|c0=c0",
                                 "-ar", RATE, "-f", "f32le", "-"]).stdout, np.float32)


def clips(package: Path):
    """(frames, flicks per frame, [(start flicks, blob, words, text)])."""
    sys.path.insert(0, str(ROOT / "python"))
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import read
    pkg = fb.ScenePackage.GetRootAs(read(package.read_bytes()).ir)
    frame = FLICKS * pkg.FrameRate().Den() // pkg.FrameRate().Num()
    comp, solved = pkg.Composition(), pkg.Baked()
    out = []
    for i in range(comp.NarrationsLength()):
        n = comp.Narrations(i)
        digest = bytes(pkg.Blobs(n.Blob()).Digest().Bytes())
        words = [(w.C0(), w.C1(), w.T0(), w.T1()) for w in map(n.Words, range(n.WordsLength()))]
        out.append((solved.Solved(n.Interval()).Start() * frame, digest.hex(), words, n.Text().decode()))
    return solved.Solved(comp.Timing().Root()).End(), frame, sorted(out)


def lag(sound: np.ndarray, take: np.ndarray, start: int) -> int:
    """Where a second from the middle of `take` lies in `sound`, from where a start at `start` puts it, in samples."""
    at, n, reach = len(take) // 2, RATE, 2000
    a, b = take[at:at + n], sound[start + at - reach:start + at + n + reach]
    return int(np.argmax(np.correlate(b, a, "valid"))) - reach


def write_scene(where: Path, count: int) -> None:
    """A scene of `count` takes, the two locked ones in turn, with its project and its lock directory."""
    lock = where / "scene.lock"
    (lock / "assets/narr").mkdir(parents=True)
    (where / "palladion.json").write_text('{"format": "palladion.project/1", "project": "palladion-master-check"}\n')
    (lock / "lock.json").write_text(
        '{"format": "palladion.lock/1", "project": "palladion-master-check", "scene": "scene"}\n')
    for i in range(count):
        shutil.copyfile(TAKES[i % 2], lock / f"assets/narr/s{i:02d}.json")
    specs = [json.loads(TAKES[i % 2].read_text())["request"]["spec"] for i in range(count)]
    (where / "plan.json").write_text(json.dumps(specs))
    (where / "scene.py").write_text(SCENE)


def write_clip_scene(where: Path, store: Path, picture=("-f", "lavfi", "-i", "testsrc2=s=320x180:r=30:d=2"), seconds: float = 2,
                     scene: str = CLIP_SCENE) -> Path:
    """`scene` with one bound video, `picture` as ffmpeg reads it, whose sound, noise, runs on for half a second more. Returns
    the file."""
    sys.path += [str(ROOT / "python/palladion_materializer/src"), str(ROOT / "python/palladion_materializer/tests")]
    from entries import video_entry
    from palladion_materializer.blobstore.local import BlobStore
    from palladion_materializer.formats import LockDirectory, request_identity
    from palladion_materializer.ingest import probe_video

    where.mkdir()
    clip = where / "clip.mp4"
    out_of([tool("ffmpeg"), "-v", "error", *picture, "-f", "lavfi", "-i", f"anoisesrc=d={seconds + .5}:a=0.2:seed=5:r=48000", "-vf",
            "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p,"
            "setparams=colorspace=bt709:color_primaries=bt709:color_trc=bt709:range=tv", "-c:v", "mpeg4", "-q:v", "1", "-c:a", "aac", clip])
    request = {"id": "gen/clip", "kind": "video", "tier": "draft",
               "spec": {"provider": "openrouter", "aspect": [16, 9], "model": "alibaba/wan-3.0", "audio": True,
                        "prompt": "a test card", "duration_s": seconds}}
    entry = video_entry(BlobStore(store).put_bytes(clip.read_bytes()), request)
    entry.update(tier="draft", size=clip.stat().st_size, conditioning=[], rendition={"resolution": "480p"}, go_ahead=None,
                 media=probe_video(clip), request=request_identity(request))
    entry["provenance"]["generated_rendition"] = entry["rendition"]
    (where / "palladion.json").write_text('{"format": "palladion.project/1", "project": "palladion-master-check"}\n')
    LockDirectory.create(where / "scene.lock", "palladion-master-check", "scene").write_asset("gen/clip", entry)
    (where / "scene.py").write_text(scene)
    return clip


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--minutes", type=float, default=8.2)
    ap.add_argument("--preset", default="preview")
    ap.add_argument("--size", default="640x360")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="pld-master-"))
    # Under /tmp: a socket's path has little room, and macOS's own temporary directory takes most of it.
    runtime = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache"),
           "PALLADION_DAEMON": str(BIN / "palladiond")}
    failed: list[str] = []

    def hold(ok: bool, what: str) -> None:
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failed.append(what)

    try:
        seconds_of = [json.loads(t.read_text())["media"]["duration_flicks"] / FLICKS + 0.35 for t in TAKES]
        count = 1
        while sum(seconds_of[i % 2] for i in range(count)) < a.minutes * 60:
            count += 1
        write_scene(scratch, count)
        out = scratch / "out"

        def encode(scene: Path, to: Path) -> str:
            p = subprocess.run([sys.executable, str(scene / "scene.py"), "--encode", "--out", str(to), "--preset",
                                a.preset, "--size", a.size], env=env, capture_output=True, text=True)
            if p.returncode:
                sys.exit(f"scene.py --encode exited {p.returncode}:\n{p.stderr[-4000:]}")
            return p.stderr

        t0 = time.perf_counter()
        encode(scratch, out)
        report = json.loads((out / "report.json").read_text())
        jobs = {j["job"]: j for j in report["jobs"]}
        video, vtt, package = out / "scene.mp4", out / "scene.vtt", out / "scene.pldn"
        frames, frame, spoken = clips(package)
        seconds = frames * frame / FLICKS
        hold(seconds >= a.minutes * 60, f"{seconds / 60:.2f} minutes, {frames} frames, {len(spoken)} takes")

        probe = json.loads(out_of([tool("ffprobe"), "-v", "error", "-show_streams", "-count_packets", "-of", "json",
                                   video]).stdout)["streams"]
        v = next(s for s in probe if s["codec_type"] == "video")
        s = next(s for s in probe if s["codec_type"] == "audio")
        hold((v["codec_name"], v["codec_tag_string"], v["avg_frame_rate"], int(v["nb_read_packets"])) ==
             ("hevc", "hvc1", "60/1", frames), f"picture: {v['codec_name']} {v['codec_tag_string']} "
             f"{v['avg_frame_rate']} fps, {v['nb_read_packets']} frames, transfer {v.get('color_transfer')}")
        # As the file states them, not as they were checked before it took its name.
        times = np.array([[float(x) for x in line.split(",")[:2]] for line in out_of(
            [tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time,duration_time",
             "-of", "csv=p=0", video]).stdout.decode().split()])
        hold(len(times) == frames and np.abs(times[:, 0] - np.arange(frames) / 60).max() < 2e-6 and
             np.abs(times[:, 1] - 1 / 60).max() < 2e-6 and abs(float(v["start_time"])) < 1e-9,
             "every frame lasts 1/60 s, the first at 0")
        hold(abs(float(v["duration"]) - seconds) < 1e-3 and abs(float(s["duration"]) - seconds) < 1e-3 and
             (s["codec_name"], s["sample_rate"], s["channels"]) == ("aac", "48000", 2),
             f"sound: {s['codec_name']} {s['sample_rate']} x{s['channels']}, {s['duration']} s beside {v['duration']} s")

        sound = pcm(video)
        store = Path(out_of([BIN / "palladion", "blob-root"], env=env).stdout.decode().strip())
        takes = {d: pcm(store / "sha256" / d[:2] / d) for d in {c[1] for c in spoken}}
        lags = [lag(sound, takes[d], round(start * RATE / FLICKS)) for start, d, _, _ in spoken]
        hold(all(abs(x) <= 1 for x in lags), f"takes off their solved starts by {lags} samples")

        meter = out_of([tool("ffmpeg"), "-hide_banner", "-nostats", "-i", video, "-map", "0:a:0", "-af",
                        "ebur128=peak=true:framelog=quiet", "-f", "null", "-"]).stderr.decode()
        loud = float(re.findall(r"I:\s*(-?[\d.]+) LUFS", meter)[-1])
        peak = float(re.findall(r"Peak:\s*(-?[\d.]+) dBFS", meter)[-1])
        hold(abs(loud + 14) <= 1 and peak <= -0.5, f"{loud} LUFS, peak {peak} dBTP")

        text = vtt.read_text()
        cues = re.findall(r"(\d\d):(\d\d):(\d\d)\.(\d{3}) --> (\d\d):(\d\d):(\d\d)\.(\d{3})\n((?:.+\n)+)", text)
        at = [int(h) * 3600 + int(m) * 60 + int(x) + int(ms) / 1000 for h, m, x, ms, *_ in cues]
        words = [w for c in cues for w in c[8].split()]
        want = [(start + t0, text[c0:c1]) for start, _, ws, text in spoken for c0, c1, t0, _ in ws]
        hold(words == [w for _, w in want], f"{len(cues)} captions say the {len(want)} words in order")
        k, off = 0, 0.0
        for t, c in zip(at, cues, strict=True):
            off = max(off, abs(t - want[k][0] / FLICKS))
            k += len(c[8].split())
        hold(off <= 0.00051, f"each at its first word, at most {off * 1000:.2f} ms off")

        bare = {**env, "PATH": "/nonexistent"}
        alone = scratch / "alone"
        alone.mkdir()
        n = out_of([BIN / "palladion", "master", package, "--preset", a.preset, "--size", a.size, "--out",
                    alone / "again.mp4", "--json"], env=bare)
        again = json.loads(n.stdout)
        hold(again["ok"] and again["encode"]["frames"] == frames and (alone / "again.vtt").read_bytes() == vtt.read_bytes(),
             "palladion master with no Python: the same captions, as many frames")

        # Killed once the join is writing its file: the previous video, and still so when its ffmpeg has ended. The join of a
        # short video takes about 30 ms, so a run can end before the signal reaches it: such a run says nothing and is
        # started again.
        before, words_before = video.read_bytes(), vtt.read_bytes()
        tries, killed = 0, False
        while not killed and tries < 20:
            tries += 1
            q = subprocess.Popen([str(BIN / "palladion"), "master", str(package), "--preset", a.preset, "--size", a.size,
                                  "--out", str(video)], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            joining = False
            while q.poll() is None and not joining:
                try:
                    joining = any(f.stat().st_size > 0 for f in out.glob(".*.finished.*.mp4"))
                except FileNotFoundError:  # it took the video's name meanwhile
                    continue
                time.sleep(0 if joining else 0.002)
            q.send_signal(signal.SIGKILL)
            # Met while it joined: its file is still under the name it is written by.
            killed = q.wait() == -signal.SIGKILL and any(out.glob(".*.finished.*.mp4"))
            if not killed:  # it finished: what it wrote is the video the next try has to leave
                before, words_before = video.read_bytes(), vtt.read_bytes()
        hold(killed, f"a master killed while it joins, at try {tries}")
        time.sleep(3)
        hold(video.read_bytes() == before and vtt.read_bytes() == words_before,
             "it leaves the previous video and captions")

        # One take; then the word its second caption opens with, a hundredth of a second later.
        short, short_out = scratch / "short", scratch / "short-out"
        write_scene(short, 1)
        encode(short, short_out)
        old = json.loads((short_out / "report.json").read_text())["jobs"][0]["package_hash"]
        first, video_before = (short_out / "scene.vtt").read_text(), (short_out / "scene.mp4").read_bytes()
        entry_file = short / "scene.lock/assets/narr/s00.json"
        entry = json.loads(entry_file.read_text())
        spoken_words = entry["speech"]["words"]
        # The word that opens the second caption: how many words the first one has.
        opening = len(re.findall(r"-->[^\n]*\n((?:.+\n)+)", first)[0].split())
        later = spoken_words[opening]
        later["t0"] += FLICKS // 100
        later["t1"] = max(later["t1"], later["t0"])
        entry_file.write_text(json.dumps(entry))
        subprocess.run([sys.executable, str(short / "scene.py"), "--build", "--out", str(short_out)], env=env,
                       capture_output=True, text=True, check=True)
        command = [str(BIN / "palladion"), "master", str(short_out / "scene.pldn"), "--preset", a.preset, "--size", a.size,
                   "--out", str(short_out / "scene.mp4")]
        r = subprocess.run([*command, "--package-hash", old], env=env, capture_output=True, text=True)
        hold(r.returncode == 1 and "PACKAGE_CHANGED" in r.stderr and (short_out / "scene.mp4").read_bytes() == video_before and
             (short_out / "scene.vtt").read_text() == first, "a package whose words changed is not the caller's")
        lossless = short_out / "scene.mkv"
        out_of([*command[:-1], str(lossless), "--sink", "readback"], env=env)
        own = (short_out / "scene.mkv.vtt").read_text()
        hold(lossless.exists() and own != first and (short_out / "scene.vtt").read_text() == first,
             "the lossless video of the new package has captions of its own")
        out_of(command, env=env)
        moved = (short_out / "scene.vtt").read_text()
        words_only = re.compile(r"^.*-->.*$", re.M)
        hold(moved == own and words_only.sub("", moved) == words_only.sub("", first),
             "mastered again, the same captions at their new time")

        env["PALLADION_BLOB_ROOT"] = str(scratch / "blobs")
        take = pcm(write_clip_scene(scratch / "clip", scratch / "blobs"))[:2 * RATE]
        encode(scratch / "clip", scratch / "clip-out")
        sound = pcm(scratch / "clip-out/scene.mp4")
        off, start = lag(sound, take, 3 * RATE // 2), 3 * RATE // 2
        around = max(np.abs(sound[:start - 2048]).max(), np.abs(sound[start + 2 * RATE + 2048:]).max())
        hold(abs(off) <= 1 and around < 1e-3 and np.abs(sound[start:start + 2 * RATE]).max() > 0.1,
             f"a clip's sound is {off} samples off its slot, and there is none past the clip's end")

        measured = {"minutes": seconds / 60, "frames": frames, "wall_seconds": time.perf_counter() - t0,
                    "encode": jobs["encode"], "master": jobs["master"], "video_bytes": len(before), "failed": failed}
        (a.out / "master-check.json").write_text(json.dumps(measured, indent=2) + "\n")
        shutil.copy(vtt, a.out / "scene.vtt")
        m = jobs["master"]
        print(f"encode {jobs['encode']['seconds']} s, mix {m['mix_seconds']} s, join {m['join_seconds']} s, "
              f"master {m['seconds']} s")
    finally:
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(runtime, ignore_errors=True)
    print("failed: " + "; ".join(failed) if failed else "master-check: all held")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
