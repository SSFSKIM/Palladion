"""The gate's job `films`: every film of SUPPORTED made, whole or as stills.

    python3 films/check.py --out DIR [--keep] [FILM ...]

One is linted with --strict and encoded at 1080p with its bought speech, as its author's last command makes it. It holds
when the run succeeds, no line of speech was rehearsed, the video has exactly its shots' frames, its sound their length
and the loudness of a delivery, the captions say every spoken word once and in order, and a small picture each STEP
seconds shows what the film's own pictures.png shows. DIR gets each film's report, its pictures and what its run
printed, and films.json with the seconds; the videos stay out of it.

The words after a film's name in SUPPORTED are options of its command (`--shutter-angle 180`). A film with `stills` there
would keep the card for an hour or more as a video. All its scenes are built and linted with --strict, and of each scene a
picture is drawn every STEP seconds, and its last one: these are compared. No line of speech may have been rehearsed here
either. Frames, sound and captions are the encoder's, which the films made whole go through. What a film reads from the
blob store is put in its place first (films/lay.py). A film with `linux` there is left out on a Mac, which the job says;
named on the command line it is made there too.

pictures.png is the film as somebody last looked at it. When the engine changes a film's look on purpose, look at the
two sheets (DIR has the new one), then write the new one with --keep.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import html
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

import numpy as np

from lay import lay

HERE = Path(__file__).resolve().parent
STEP, WIDE, HIGH, ROW = 10, 480, 270, 8  # seconds between pictures, a picture's size, pictures in a row of the sheet
OFF, SOME = 40, 60  # a picture is another one when more than SOME of its pixels are off by more than OFF


def probe(video):
    out = json.loads(subprocess.run(
        ["ffprobe", "-v", "error", "-count_packets", "-show_entries", "stream=codec_type,nb_read_packets,duration",
         "-of", "json", video], check=True, capture_output=True, text=True).stdout)
    return {s["codec_type"]: s for s in out["streams"]}


def captions(file):
    """What the captions say, without their times."""
    cues = file.read_text().split("\n\n")[1:]
    return html.unescape(" ".join(re.sub(r"<[^>]*>", "", line) for cue in cues for line in cue.splitlines()
                                  if "-->" not in line)).split()


def spoken(package):
    """The words a scene's package speaks, line after line as they are heard."""
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import ir_span
    data = package.read_bytes()
    p = fb.ScenePackage.GetRootAs(data, ir_span(data)[0])
    c, solved = p.Composition(), p.Baked()
    lines = [c.Narrations(i) for i in range(c.NarrationsLength())]
    lines.sort(key=lambda n: solved.Solved(n.Interval()).Start())
    return [w for n in lines for w in n.Text().decode().split()]


def rgb(*source):
    """ffmpeg's picture of `source`, as bytes."""
    return subprocess.run(["ffmpeg", "-v", "error", *source, "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], check=True,
                          capture_output=True).stdout


def pictures(video, length):
    """A small picture of each STEP seconds, stacked."""
    def one(t):
        return rgb("-threads", "2", "-ss", str(t), "-i", video, "-frames:v", "1", "-vf", f"scale={WIDE}:{HIGH}:flags=area")
    with ThreadPoolExecutor(4) as pool:
        return np.frombuffer(b"".join(pool.map(one, range(0, int(length), STEP))), np.uint8).reshape(-1, HIGH, WIDE, 3)


def stills(out, scenes):
    """[(scene, second)] and their pictures, stacked, from the storyboard that each scene's run left."""
    at, small = [], []
    for name, package in scenes:
        for n in range(1, 1000):
            page = (out/package).with_suffix(f".storyboard.{n}.png")
            if not page.exists():
                break
            told = json.loads(page.with_name(page.name + ".json").read_text())
            across, down = min(len(told["cells"]), told["columns"]), -(-len(told["cells"])//told["columns"])
            whole = np.frombuffer(rgb("-i", page), np.uint8).reshape(4 + down*(HIGH + 26), 4 + across*(WIDE + 4), 3)  # a rim of 4, a caption of 22
            for c in told["cells"]:
                y, x = 4 + c["cell"]//told["columns"]*(HIGH + 26), 4 + c["cell"]%told["columns"]*(WIDE + 4)
                at.append(f"{name} {c['seconds']:g}"), small.append(whole[y:y + HIGH, x:x + WIDE])
    return at, np.ascontiguousarray(small)


def save(small, sheet):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{WIDE}x{HIGH}", "-i", "-",
                    "-vf", f"tile={ROW}x{-(-len(small)//ROW)}", "-frames:v", "1", sheet], input=small.tobytes(), check=True)


def kept(sheet, count):
    """The pictures of a sheet that `save` wrote."""
    rows = -(-count//ROW)
    whole = np.frombuffer(rgb("-i", sheet), np.uint8)
    if whole.size != rows*HIGH*ROW*WIDE*3:
        return None
    return whole.reshape(rows, HIGH, ROW, WIDE, 3).swapaxes(1, 2).reshape(-1, HIGH, WIDE, 3)[:count]


def changed(small, old, at):
    """Where the eye sees another picture: [(second, pixels)], a pixel counting once a colour is off by OFF of 255."""
    off = (abs(small.astype(int) - old).max(axis=3) > OFF).sum(axis=(1, 2))
    return [(t, int(n)) for t, n in zip(at, off) if n > SOME]


def check(name, how, out, log, sheet):
    """[what is wrong with the film], and its figures. What its run prints goes to `log`, its pictures to `sheet`."""
    lay([name])
    start = time.monotonic()
    whole = "stills" not in how
    make = ["--encode"] if whole else ["--storyboard", "--every", str(STEP)]
    run = subprocess.run([sys.executable, HERE/name/"film.py", "--strict", *make, *(o for o in how if o not in ("stills", "linux")), "--out", out], text=True,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    row = dict(film=name, seconds=round(time.monotonic() - start, 1))
    log.write_text(run.stdout)
    if run.returncode:
        return [f"exit status {run.returncode}: {run.stdout[-3000:]}"], row
    video, report = out/"film.mp4", json.loads((out/"report.json").read_text())
    if whole and not video.exists():
        return [f"no film.mp4, but {sorted(p.name for p in out.glob('film*'))}: is a line not bought?"], row
    film = json.loads((out/"film.film.json").read_text())
    frames, rate = sum(s["end"] - s["first"] for s in film["shots"]), film["rate"][0]/film["rate"][1]
    row.update(frames=frames, length_s=round(frames/rate, 2), shots=len(film["shots"]))
    said, wrong = [w for shot in film["shots"] for w in spoken(out/shot["package"])], []
    if whole:
        streams = probe(video)
        if int(streams["video"]["nb_read_packets"]) != frames:
            wrong.append(f"{streams['video']['nb_read_packets']} frames, and the shots have {frames}")
        if "audio" not in streams or abs(float(streams["audio"]["duration"]) - frames/rate) > 1/rate:
            wrong.append(f"the sound is not as long as the picture: {streams.get('audio')}")
        master = next(j for j in report["jobs"] if j["job"] == "master")
        if not abs((master["loudness"] or -99) + 14) <= 1:  # LUFS, as every master is made; a silent one has none
            wrong.append(f"the sound's loudness is {master['loudness']} LUFS, not -14")
        shown = captions(out/"film.vtt")
        if shown != said:
            wrong.append(f"the captions have {len(shown)} words, and {len(said)} are spoken")
        at, small = range(0, int(frames/rate), STEP), pictures(video, frames/rate)
    else:
        if silent := [s["name"] for s in report["shots"] if "rehearsal" in json.loads((out/s["report"]).read_text())]:
            wrong.append(f"lines not bought, in {silent}")
        at, small = stills(out, dict.fromkeys((s["name"], s["package"]) for s in film["shots"]))
    row.update(words=len(said), pictures=len(small))
    save(small, sheet)
    if (file := HERE/name/"pictures.png").exists():
        old = kept(file, len(small))
        if old is None:
            wrong.append(f"the film has {len(small)} pictures, and {file.name} another number: is its length another?")
        elif off := changed(small, old, at):
            wrong.append(f"these pictures are not those of {file.name} (second, pixels of {WIDE} x {HIGH}): {off}")
    elif not whole:  # git doesn't show that it is missing
        wrong.append("there is no pictures.png to compare with: look at the new sheet, then --keep and films/README.md")
    return wrong, row


@contextmanager
def own_daemon():
    """The daemon that draws the films is this run's alone and ends with it: an idle one keeps a gigabyte of the card for
    an hour, and what is timed there next waits for a card with nothing on it."""
    with tempfile.TemporaryDirectory(prefix="pld-films-", dir="/tmp") as at:  # a socket's path is short
        os.environ["PALLADION_RUNTIME_DIR"] = at
        try:
            yield
        finally:
            subprocess.run([HERE.parent/"build/release/bin/palladion", "daemon", "stop", "--wait", "30"], stdout=subprocess.DEVNULL)


def supported():
    """Each film of SUPPORTED, and how it is made: the words after its name. A line with # is a remark."""
    lines = (HERE/"SUPPORTED").read_text().splitlines()
    return {name: how for name, *how in (line.split() for line in lines if line and line[0] != "#")}


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--keep", action="store_true", help="these pictures are right: write each film's pictures.png")
    p.add_argument("films", nargs="*")
    args = p.parse_args()
    if not args.films:
        out = [name for name, how in supported().items() if "linux" in how and sys.platform != "linux"]
        args.films = [name for name in supported() if name not in out]
        if out:
            print(f"left out here, for films/SUPPORTED has them on Linux only: {', '.join(out)}", flush=True)
    args.out.mkdir(parents=True, exist_ok=True)
    rows, failed = [], False
    for name in args.films:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)/name
            wrong, row = check(name, supported().get(name, []), out, args.out/f"{name}.log", args.out/f"{name}.pictures.png")
            if (out/"report.json").exists():
                (args.out/f"{name}.report.json").write_text((out/"report.json").read_text())
        if args.keep and (args.out/f"{name}.pictures.png").exists():
            (HERE/name/"pictures.png").unlink(missing_ok=True)  # it may be the store's own, by a link
            (HERE/name/"pictures.png").write_bytes((args.out/f"{name}.pictures.png").read_bytes())
        rows.append(row | {"wrong": wrong})
        failed |= bool(wrong)
        print(json.dumps(row), *(f"  WRONG {w}" for w in wrong), sep="\n", flush=True)
    (args.out/"films.json").write_text(json.dumps(rows, indent=1) + "\n")
    sys.exit(failed)


if __name__ == "__main__":
    with own_daemon():
        main()
