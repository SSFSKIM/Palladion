"""The gate's job `films`: every film of SUPPORTED made whole, as its author's last command makes it.

    python3 films/check.py --out DIR [FILM ...]

Each is linted with --strict and encoded at 1080p with its bought speech. It holds when the run succeeds, no line of
speech was rehearsed, the video has exactly its shots' frames, its sound their length and the loudness of a delivery,
and the captions say every spoken word once and in order. DIR gets each film's report and what its run printed, and
films.json with the seconds; the videos stay out of it.
"""
import argparse
import html
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent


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


def check(name, out, log):
    """[what is wrong with the film], and its figures. What its run prints goes to `log`."""
    start = time.monotonic()
    run = subprocess.run([sys.executable, HERE/name/"film.py", "--strict", "--encode", "--out", out], text=True,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    row = dict(film=name, seconds=round(time.monotonic() - start, 1))
    log.write_text(run.stdout)
    if run.returncode:
        return [f"exit status {run.returncode}: {run.stdout[-3000:]}"], row
    video = out/"film.mp4"
    if not video.exists():
        return [f"no film.mp4, but {sorted(p.name for p in out.glob('film*'))}: is a line not bought?"], row
    film = json.loads((out/"film.film.json").read_text())
    frames, rate = sum(s["end"] - s["first"] for s in film["shots"]), film["rate"][0]/film["rate"][1]
    row.update(frames=frames, length_s=round(frames/rate, 2), shots=len(film["shots"]))
    streams, wrong = probe(video), []
    if int(streams["video"]["nb_read_packets"]) != frames:
        wrong.append(f"{streams['video']['nb_read_packets']} frames, and the shots have {frames}")
    if "audio" not in streams or abs(float(streams["audio"]["duration"]) - frames/rate) > 1/rate:
        wrong.append(f"the sound is not as long as the picture: {streams.get('audio')}")
    master = next(j for j in json.loads((out/"report.json").read_text())["jobs"] if j["job"] == "master")
    if not abs((master["loudness"] or -99) + 14) <= 1:  # LUFS, as every master is made; a silent one has none
        wrong.append(f"the sound's loudness is {master['loudness']} LUFS, not -14")
    said = [w for shot in film["shots"] for w in spoken(out/shot["package"])]
    shown = captions(out/"film.vtt")
    if shown != said:
        wrong.append(f"the captions have {len(shown)} words, and {len(said)} are spoken")
    row["words"] = len(said)
    return wrong, row


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("films", nargs="*", default=(HERE/"SUPPORTED").read_text().split())
    args = p.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    rows, failed = [], False
    for name in args.films:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)/name
            wrong, row = check(name, out, args.out/f"{name}.log")
            if (out/"report.json").exists():
                (args.out/f"{name}.report.json").write_text((out/"report.json").read_text())
        rows.append(row | {"wrong": wrong})
        failed |= bool(wrong)
        print(json.dumps(row), *(f"  WRONG {w}" for w in wrong), sep="\n", flush=True)
    (args.out/"films.json").write_text(json.dumps(rows, indent=1) + "\n")
    sys.exit(failed)


if __name__ == "__main__":
    main()
