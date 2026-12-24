"""C7's `chunk-check`: what an edit, a kill and a neighbour cost a video made in chunks (A2's incremental render, A4's
chunk bullet, C7's resume), on real scenes through `scene.py --build` and `palladion master`.

- one frame more or fewer in an early beat: every chunk after the edited one is the earlier video's, and nothing after
  it is drawn; the timestamps are continuous;
- beats that grow and shrink among beats too dense to cut at every one: the cuts are found again a few windows on;
- an edit that changes the durations of two beats: only chunks with a frame whose render key is new are encoded;
- the joined video decodes to exactly its chunks decoded one by one; the lossless one to the rendered frames, bit for bit;
- the daemon killed partway: the same command finishes, and what was encoded before the kill is not encoded again;
- a sheet asked for during a master comes back before the master does;
- two masters at once over a store bounded to nothing both finish; a chunk damaged in the store is encoded again.

    python3 cpp/media/tests/chunk_check.py --out DIR [--preset preview] [--size 640x360]

Runs a daemon of its own. Writes DIR/chunk-check.json. Exit 0 when everything holds.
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
from master_check import BIN, FLICKS, LOOP, TAKES, out_of, pictures_env, tool, write_scene

WINDOW = 120  # media::CutRule at 60 fps

# Beats of `plan.json`: each draws a shape of its own over the beat's frames and leaves nothing behind.
BEATS = '''
import json
from pathlib import Path
import palladion as P

plan = json.loads(Path(__file__).with_name("plan.json").read_text())
s = P.Scene(fps=60)
beats = []
for i, (n, frames) in enumerate(plan):
    m = P.Square(side_length=1 + (n * 37 % 100) / 50, color=P.BLUE if n % 2 else P.YELLOW, key=f"beat{n}")
    m.shift(P.RIGHT * ((n * 53 % 70) / 10 - 3.5))
    beats += [P.Create(m, run_time=(frames - 1) / 60, rate_func=P.linear), P.FadeOut(m, run_time=1 / 60)]
s.timeline = P.Sequential(*beats)
if __name__ == "__main__":
    P.run(s)
'''


def frame_md5(file: Path) -> list[str]:
    text = out_of([tool("ffmpeg"), "-v", "error", "-i", file, "-map", "0:v:0", "-f", "framemd5", "-"]).stdout.decode()
    return [line.rsplit(",", 1)[1].strip() for line in text.splitlines() if line and line[0] != "#"]


class Bench:
    def __init__(self, scratch: Path, env: dict[str, str], preset: str, size: str):
        self.scratch, self.env, self.preset, self.size = scratch, env, preset, size

    def build(self, scene: Path) -> Path:
        out = scene / "out"
        p = subprocess.run([sys.executable, str(scene / "scene.py"), "--build", "--out", str(out)], env=self.env,
                           capture_output=True, text=True)
        if p.returncode:
            sys.exit(f"{scene}/scene.py --build exited {p.returncode}:\n{p.stderr[-4000:]}")
        return out / "scene.pldn"

    def beats(self, name: str, plan: list[tuple[int, int]]) -> Path:
        scene = self.scratch / name
        scene.mkdir(exist_ok=True)
        (scene / "scene.py").write_text(BEATS)
        (scene / "plan.json").write_text(json.dumps(plan))
        return self.build(scene)

    def command(self, package: Path, out: Path, *flags: str, size: str | None = None) -> list[str]:
        return [str(BIN / "palladion"), "master", str(package), "--preset", self.preset, "--size", size or self.size,
                "--out", str(out), "--json", *flags]

    def master(self, package: Path, out: Path, *flags: str, size: str | None = None, env: dict[str, str] | None = None):
        """(the command's JSON, the video's list)."""
        p = subprocess.run(self.command(package, out, *flags, size=size), env=env or self.env, capture_output=True, text=True)
        if p.returncode:
            sys.exit(f"palladion master exited {p.returncode}:\n{p.stderr[-4000:]}")
        return json.loads(p.stdout), json.loads(Path(f"{out}.json").read_text()), p.stderr

    def store(self) -> Path:
        return Path(self.env["PALLADION_CACHE_DIR"]) / "chunks"

    def files(self, listing: dict) -> list[Path]:
        at = self.store() / listing["render_epoch"][:16]
        return [next(at.joinpath(c["key"]).glob("stream.*")) for c in listing["chunks"]]


def made(listing: dict) -> list[dict]:
    return [c for c in listing["chunks"] if c["made"]]


def fresh_frames(before: dict, after: dict) -> set[int]:
    had = {f["render_key"] for f in before["frames"]}
    return {f["frame"] for f in after["frames"] if f["render_key"] not in had}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--preset", default="preview")
    ap.add_argument("--size", default="640x360")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="pld-chunks-"))
    runtime = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache"),
           "PALLADION_DAEMON": str(BIN / "palladiond")}
    env.pop("PALLADION_CHUNK_STORE_GB", None)
    b = Bench(scratch, env, a.preset, a.size)
    failed: list[str] = []
    measured: dict = {}

    def hold(ok: bool, what: str) -> None:
        print(("ok    " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failed.append(what)

    try:
        t0 = time.perf_counter()
        # Narrated, two locked takes, animation inside each beat; then one frame more, and one fewer, in the first beat.
        scene = scratch / "narrated"
        write_scene(scene, 2)
        beat_end = round((json.loads(TAKES[0].read_text())["media"]["duration_flicks"] / FLICKS + 0.35) * 60)
        text = (scene / "scene.py").read_text()
        video = scratch / "narrated.mp4"
        first, before, _ = b.master(b.build(scene), video)
        for name, wait in (("more", "0.35 + (i == 0) / 60"), ("fewer", "0.35 - (i == 0) / 60")):
            (scene / "scene.py").write_text(text.replace("P.Wait(0.35)", f"P.Wait({wait})"))
            result, after, _ = b.master(b.build(scene), video)
            again = made(after)
            start = again[0]["first"]
            hold(len(after["frames"]) - len(before["frames"]) == (1 if name == "more" else -1) and len(again) == 1 and
                 start <= beat_end <= start + again[0]["count"],
                 f"a frame {name} at the first beat's end: {len(again)} of {len(after['chunks'])} chunks encoded, frames "
                 f"{start} to {start + again[0]['count']}; {result['encode']['seconds']:.2f} s, whole "
                 f"{first['encode']['seconds']:.2f} s")
            probe = out_of([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time",
                            "-of", "csv=p=0", video]).stdout.decode().split()
            at = np.array([float(x.strip(",")) for x in probe])
            hold(len(at) == len(after["frames"]) and np.abs(at - np.arange(len(at)) / 60).max() < 2e-6,
                 "every frame at n / rate, from 0")

        # Dense beats: 6 to 25 frames each.
        dense = [(i, 6 + i * 7919 % 20) for i in range(260)]
        _, before, _ = b.master(b.beats("dense", dense), scratch / "dense.mp4")
        for name, by in (("grows by 1", 1), ("shrinks by 3", -3), ("grows by 40", 40)):
            edited = [(i, n + by if i == 60 else n) for i, n in dense]
            _, after, _ = b.master(b.beats("dense", edited), scratch / "dense.mp4")
            count = sum(c["count"] for c in made(after))
            fresh = fresh_frames(before, after)
            hold(count <= 8 * WINDOW + max(by, 0) and fresh and
                 fresh <= {f["frame"] for f in after["frames"] if f["source"] != "chunk"},
                 f"a dense beat {name}: {count} of {len(after['frames'])} frames encoded again, {len(fresh)} of them new")

        # Two beats of longer ones take other lengths: every chunk encoded has a frame that is new.
        sparse = [(1000 + i, 150 + i * 7919 % 200) for i in range(12)]
        whole, before, _ = b.master(b.beats("sparse", sparse), scratch / "sparse.mp4")
        edited = [(n, frames + {3: 25, 8: -40}.get(i, 0)) for i, (n, frames) in enumerate(sparse)]
        _, after, _ = b.master(b.beats("sparse", edited), scratch / "sparse.mp4")
        fresh = fresh_frames(before, after)
        spans = [range(c["first"], c["first"] + c["count"]) for c in made(after)]
        hold(all(fresh & set(r) for r in spans) and fresh <= {f for r in spans for f in r},
             f"two durations changed: {len(spans)} of {len(after['chunks'])} chunks encoded, each with a new frame")

        # The join against its parts.
        parts = [h for f in b.files(after) for h in frame_md5(f)]
        joined = frame_md5(scratch / "sparse.mp4")
        hold(joined == parts and len(joined) == len(after["frames"]),
             f"the joined video decodes to its {len(after['chunks'])} chunks' {len(parts)} frames")
        small = b.beats("small", [(2000, 130), (2001, 200), (2002, 9)])
        result, listing, _ = b.master(small, scratch / "small.mkv", "--sink", "readback", size="320x180")
        by_loop = result["encode"]["renderer"] == "loop"
        out_of([BIN / "palladion", "render", small, "--preset", a.preset, "--size", "320x180", "--no-cache", "--out",
                scratch / "raw"], env=pictures_env(env))
        names = sorted((scratch / "raw/frames").glob("*.rgba"), key=lambda p: int(p.stem))
        raw = b"".join(p.read_bytes() for p in names)
        got = out_of([tool("ffmpeg"), "-v", "error", "-i", scratch / "small.mkv", "-map", "0:v:0", "-f", "rawvideo",
                      "-pix_fmt", "rgba", "-"]).stdout
        if by_loop:  # its frames differ a little from the present renderer's; loop_check.py holds them to the loop's own
            far = np.frombuffer(got, np.uint8).astype(np.int16) - np.frombuffer(raw, np.uint8) if len(got) == len(raw) else [99]
            hold(len(listing["chunks"]) > 1 and len(names) == 339 and np.sqrt(np.mean(np.square(far, dtype=np.float32))) < 1,
                 f"the lossless video in {len(listing['chunks'])} chunks is near the present renderer's frames")
        else:
            hold(len(listing["chunks"]) > 1 and len(names) == 339 and got == raw,
                 f"the lossless video in {len(listing['chunks'])} chunks is the rendered frames, bit for bit")
        # Each frame of the hardware chunks against its source: none lost, repeated or moved.
        _, listing, _ = b.master(small, scratch / "small.mp4", size="320x180")
        lossy = out_of([tool("ffmpeg"), "-v", "error", "-i", scratch / "small.mp4", "-map", "0:v:0", "-f", "rawvideo",
                        "-pix_fmt", "gray", "-vf", "scale=out_range=full", "-"]).stdout
        lossy = np.frombuffer(lossy, np.uint8).reshape(-1, 180 * 320).astype(np.float32)
        source = np.frombuffer(raw, np.uint8).reshape(-1, 180 * 320, 4)[:, :, :3] @ np.array([.2126, .7152, .0722], np.float32)
        near = [int(np.argmin([np.mean((lossy[i] - source[k]) ** 2) for k in range(max(0, i - 3), min(len(source), i + 4))]))
                + max(0, i - 3) for i in range(0, len(lossy), 3)]
        error = float(np.sqrt(np.mean((lossy - source) ** 2))) if lossy.shape == source.shape else 255.0
        moved = sum(k != i for i, k in zip(range(0, len(lossy), 3), near, strict=True))
        hold(error < 6 and moved <= len(near) // 50, f"the hardware chunks show their own frames: rms {error:.2f}, "
             f"{moved} of {len(near)} nearer a neighbour's")

        # A damaged chunk.
        victim = b.files(after)[2]
        data = bytearray(victim.read_bytes())
        data[len(data) // 2] ^= 0xFF
        victim.write_bytes(data)
        _, listing, said = b.master(scratch / "sparse/out/scene.pldn", scratch / "sparse.mp4")
        # The encoder may code the same frames a little differently after another history: the chunk is held to its own file.
        again, c = frame_md5(scratch / "sparse.mp4"), after["chunks"][2]
        chunk = slice(c["first"], c["first"] + c["count"])
        hold([m["key"] for m in made(listing)] == [c["key"]] and "damaged" in said and len(again) == len(joined) and
             again[:chunk.start] == joined[:chunk.start] and again[chunk.stop:] == joined[chunk.stop:] and
             again[chunk] == frame_md5(b.files(listing)[2]),
             "a damaged chunk is found and encoded again, and the rest of the video is the same")

        # The daemon killed once some chunks are published.
        long = b.beats("long", [(3000 + i, 140 + i * 7919 % 100) for i in range(36)])
        out = scratch / "long.mp4"
        p = subprocess.Popen(b.command(long, out, size="1280x720"), env=env, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True)
        epoch = b.store() / before["render_epoch"][:16]
        earlier = {d.name for d in epoch.iterdir()}
        fresh_entries = lambda: [d for d in epoch.iterdir() if d.name[0] != "." and d.name not in earlier]  # noqa: E731
        while p.poll() is None and len(fresh_entries()) < 4:
            time.sleep(0.005)
        status = out_of([BIN / "palladion", "daemon", "status"], env=env).stdout.decode()
        os.kill(int(re.search(r"palladiond pid (\d+)", status)[1]), signal.SIGKILL)
        published = len(fresh_entries())
        stdout, stderr = p.communicate()
        result = json.loads(stdout) if p.returncode == 0 else {"encode": {"chunks": 0, "chunks_made": 0}}
        n = result["encode"]
        hold(p.returncode == 0 and 0 < n["chunks_made"] <= n["chunks"] - published + 1,
             f"the daemon killed after {published} of {n['chunks']} chunks: the same command finished with "
             f"{n['chunks_made']} more" + ("" if p.returncode == 0 else f": {stderr[-1000:]}"))
        listing = json.loads(Path(f"{out}.json").read_text())
        hold(frame_md5(out) == [h for f in b.files(listing) for h in frame_md5(f)], "and the video is its chunks")

        # A sheet during a master: the loop draws both at once, and the present renderer makes room for it between two chunks.
        # On the frame loop's own daemon another video, which takes turns with the master.
        shutil.rmtree(b.store())
        p = subprocess.Popen(b.command(long, out, size="1280x720"), env=env, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True)
        while p.poll() is None and not (epoch.is_dir() and fresh_entries()):
            time.sleep(0.005)
        t = time.perf_counter()
        if LOOP:
            b.master(small, scratch / "beside.mkv", "--sink", "readback", "--no-cache", size="320x180")
        else:
            out_of([BIN / "palladion", "sheet", small, "--preset", a.preset, "--size", "320x180", "--no-cache", "--out",
                    scratch / "sheet.png"], env=env)
        waited = time.perf_counter() - t
        still = p.poll() is None
        stdout, stderr = p.communicate()
        ok = p.returncode == 0
        result = json.loads(stdout) if ok else {"encode": {"jobs": 0, "seconds": 0}}
        measured["sheet_beside_master_seconds"] = waited
        measured["long"] = result["encode"]
        # A video takes about as long as the rest of the master, so which of the two ends first says nothing.
        at_once = not LOOP and result["encode"].get("renderer") == "loop"
        hold(ok and (still or LOOP) and (result["encode"]["jobs"] == 1 if at_once else result["encode"]["jobs"] >= 2),
             f"{'another video' if LOOP else 'a sheet'} during a master took {waited:.2f} s; the master went on, {result['encode']['jobs']} jobs in "
             f"{result['encode']['seconds']:.1f} s")

        # Two at once, and room for nothing.
        shutil.rmtree(b.store())
        tight = {**env, "PALLADION_CHUNK_STORE_GB": "0"}
        both = [subprocess.Popen(b.command(pkg, to, size="1280x720"), env=tight, stdout=subprocess.PIPE,
                                 stderr=subprocess.PIPE, text=True)
                for pkg, to in ((long, scratch / "one.mp4"), (long, scratch / "two.mp4"),
                                (scratch / "sparse/out/scene.pldn", scratch / "three.mp4"))]
        done = [(q.communicate(), q.returncode) for q in both]
        entries = [d for d in epoch.iterdir() if d.name[0] != "."] if epoch.is_dir() else []
        work = list((b.store() / "work").iterdir())
        hold(all(code == 0 for _, code in done) and not entries and not work,
             "three masters at once over a store with no room all finished, and nothing is left"
             + "".join(e[-500:] for (_, e), code in done if code))
        measured.update(wall_seconds=time.perf_counter() - t0, whole=whole["encode"], failed=failed)
        (a.out / "chunk-check.json").write_text(json.dumps(measured, indent=2) + "\n")
    finally:
        for e in (env, pictures_env(env)):
            subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=e, capture_output=True)
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(runtime, ignore_errors=True)
    print("failed: " + "; ".join(failed) if failed else "chunk-check: all held")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
