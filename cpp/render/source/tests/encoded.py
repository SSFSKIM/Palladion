"""Whole 2D videos into finished files, through the frame loop's NVENC sink. See video.md."""
import argparse
from fractions import Fraction
import hashlib
import json
import os
from pathlib import Path
import re
from statistics import median
import subprocess
import time

import movie
import rate
import video

BUILD = video.BUILD
SAME = ("package", "adapter", "count", "width", "height")
LEAST_DB = 35  # encode-check's bound for a scene (decode-scene)
# What a preview's file is, whoever encodes it: HEVC of sRGB pictures under BT.709's matrix in limited range (media/video.h).
STREAM = dict(codec_name="hevc", profile="Main", pix_fmt="yuv420p", color_range="tv", color_space="bt709",
              color_transfer="iec61966-2-1", color_primaries="bt709")


def tool(name):
    """The pinned one, as the programs themselves use."""
    install = os.getenv("PALLADION_INSTALL")
    return str(Path(install) / "bin" / name) if install else name


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def pictures(path):
    out = subprocess.run([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-count_packets", "-show_entries",
                          "stream=nb_read_packets,codec_name,profile,pix_fmt,width,height,color_range,color_space,color_transfer,"
                          "color_primaries,avg_frame_rate", "-of", "json", str(path)],
                         capture_output=True, text=True, check=True).stdout
    stream, = json.loads(out)["streams"]
    # One constant step between every two pictures' times.
    out = subprocess.run([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts,dts",
                          "-of", "csv=p=0", str(path)], capture_output=True, text=True, check=True).stdout
    times = [tuple(map(int, line.split(",")[:2])) for line in out.splitlines()]
    step = times[1][0] - times[0][0]
    if any(pts != dts for pts, dts in times) or [pts for pts, _ in times] != [times[0][0] + i * step for i in range(len(times))]:
        raise ValueError(f"{path.name}: the pictures' times are uneven")
    stream["step"] = step
    return dict(stream, nb_read_packets=int(stream["nb_read_packets"]))


def likeness(ours, theirs, log):
    """PSNR of each decoded picture against the first row's file. Both are lossy, and N5's function need not agree with
    tier0 to the bit, so this finds a wrong, missing or broken picture, not a slightly worse one."""
    subprocess.run([tool("ffmpeg"), "-v", "error", "-i", str(ours), "-i", str(theirs), "-lavfi",
                    f"psnr=stats_file={log.name}", "-f", "null", "-"], cwd=log.parent, check=True)
    db = [float(v) for v in re.findall(r"psnr_avg:(\S+)", log.read_text())]
    return dict(pictures=len(db), least=min(db), at=db.index(min(db)), median=median(db))


def metrics(row):
    n = row["count"]
    whole = row["open_ns"] + row["elapsed_ns"] + row["close_ns"]
    result = dict(fps=1e9 * n / row["elapsed_ns"], fps_to_file=1e9 * n / (row["open_ns"] + row["elapsed_ns"]),
                  fps_with_session=1e9 * n / whole, open_ms=row["open_ns"] / 1e6,
                  close_ms=row["close_ns"] / 1e6, cpu_ms_per_frame=row["cpu_ns"] / n / 1e6)
    listed = [(t["name"], t["ran_ns"]) for t in row["threads"]]
    encoder = row["encoder"]
    result.update({k.replace("_ns", "_ms_per_frame"): v / n / 1e6 for k, v in encoder.items() if k.endswith("_ns")})
    listed.append(("collector", encoder["collector_cpu_ns"]))  # the encoder's threads end with the file, unlisted
    result["most_queued"] = encoder["most_queued"]
    result.update({f"opening_{k[:-3]}_ms": v / 1e6 for k, v in row["opening"].items()})
    name, ran = max(listed, key=lambda t: t[1])
    result.update(busiest=name, busiest_ms_per_frame=ran / n / 1e6)
    return result


def summary(samples):
    result = {}
    for key, first in samples[0].items():
        values = [s[key] for s in samples]
        result[key] = (dict(median=median(values), low=min(values), high=max(values))
                       if isinstance(first, (int, float)) else sorted(set(map(str, values))))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="fresh directory for the complete result set")
    parser.add_argument("--shots", nargs="+", default=list(video.SHOTS))
    parser.add_argument("--size", action="append", help="WIDTHxHEIGHT (default: 1080p and 4K)")
    parser.add_argument("--frames", type=int, help="only the first frames of each shot: a check, not a video")
    parser.add_argument("--blocks", type=int, default=6, help="at least this many, rounded up to balance the rows")
    parser.add_argument("--verify-only", action="store_true", help="validated files and their comparison, no timing")
    parser.add_argument("--settings", type=rate.setting, nargs="+", metavar="POOLxWINDOW[xQUEUE_MS[xAHEAD]]",
                        default=[(os.cpu_count() or 4, 2 * max(2, (os.cpu_count() or 4) - 3), rate.QUEUE_MS, rate.AHEAD)])
    parser.add_argument("--functions", nargs="+", choices=["tier0", "coverage2d", "coverage2d.front", "coverage2d.records"], default=["tier0"],
                        help="the rows by 2D function: tier0 (named core-...), N5's (coverage-...) or both")
    parser.add_argument("--frames-too", action="store_true",
                        help="also every frame a position of its own, held ones drawn and encoded again")
    parser.add_argument("--cold", action="store_true",
                        help="also the video's own encoder, opened inside the clock beside its first frames")
    parser.add_argument("--two", action="store_true",
                        help="also two encoder sessions, on one half of the video's pictures each")
    parser.add_argument("--cold-two", action="store_true", help="also --cold with two sessions")
    parser.add_argument("--strips", action="store_true",
                        help="also encoding only the strips of a picture whose rows changed (below 1,080 lines: "
                             "whole pictures, those whose rows are all equal repeated)")
    parser.add_argument("--cold-strips", action="store_true", help="also --cold with --strips")
    parser.add_argument("--ten", action="store_true",
                        help="also each of the rows, but --frames-too, in 10 bits a sample (HEVC Main 10)")
    args = parser.parse_args()
    if args.frames is not None and args.frames < 60:
        parser.error("need at least 60 frames")
    core = {}  # a row's name: its settings, its 2D function, and how its frames and encoder sessions are taken
    for family, function in (("core", "tier0"), ("coverage", "coverage2d"), ("front", "coverage2d.front"), ("records", "coverage2d.records")):
        if function in args.functions:
            for row, arm in rate.loop_arms(family, args.settings).items():
                core.update({f"{row}{name}": (*arm[1:], function, how) for name, how, asked in (
                    ("", "runs", True), ("-each", "frames", args.frames_too), ("-cold", "cold", args.cold),
                    ("-two", "two", args.two), ("-cold-two", "cold-two", args.cold_two),
                    ("-strips", "strips", args.strips), ("-cold-strips", "cold-strips", args.cold_strips)) if asked})
    if args.ten:
        core.update({f"{row}-ten": (*arm[:-1], f"{arm[-1]}-10") for row, arm in list(core.items()) if arm[-1] != "frames"})
    rows = list(core)
    if args.verify_only and len(rows) < 2:
        parser.error("a file's pictures are held to the first row's: a verification needs a second row (--frames-too, --two)")
    sizes = [tuple(map(int, s.split("x"))) for s in args.size] if args.size else video.SIZES
    out = args.output.resolve()
    out.mkdir()
    packages = video.build_packages(args.shots, out)
    for p in packages.values():
        p["keys"] = p["keys"][:args.frames]

    def launch(shot, row, mode, width, height, index=0):
        package, count = packages[shot], len(packages[shot]["keys"])
        path = out / f"{height}-{shot}-{row}-{mode}-{index}.json"
        cmd = [BUILD / "bin/pld-source-2d", package["path"], path, *map(str, (count, width, height)), mode, "hardware",
               *map(str, core[row])]
        with path.with_suffix(".log").open("x") as log:
            if subprocess.run(cmd, env=rate.environment(mode == "encode-verify", out), stdout=log, stderr=log,
                              timeout=1800).returncode:
                raise RuntimeError(f"{path.stem} failed: {path.with_suffix('.log').read_text()[-2000:]}")
        got = json.loads(path.read_text())
        # Neighbours with equal keys are drawn once, unless every frame is asked for.
        want = count if row.endswith("-each") else video.runs(package["keys"])
        if got["package"] != package["hash"] or got["count"] != count or got["drawn"] != want:
            raise ValueError(f"{path.name}: wrong video, or {got['drawn']} frames drawn and not {want}")
        if got["overlay"] != core[row][-2]:
            raise ValueError(f"{path.name}: drawn by {got['overlay']}")
        if got["encoder"]["repeats_refused"]:
            raise ValueError(f"{path.name}: the writer refused this encoder's stream")
        if got["encoder"]["strips_refused"]:
            raise ValueError(f"{path.name}: the strips' sessions were refused")
        return got, path.with_suffix(".mp4")

    report = dict(whole=args.frames is None, cpus=os.cpu_count(), sizes={},
                  shots={k: dict(fps=p["fps"], package=p["hash"], frames=len(p["keys"]), runs=video.runs(p["keys"]))
                         for k, p in packages.items()})
    began = time.monotonic()
    for width, height in sizes:
        refs, data = {}, {"files": {}, "rows": {}}
        report["sizes"][height] = data
        for shot, package in packages.items():
            refs[shot], data["files"][shot] = {}, {}
            for row in rows:
                got, path = launch(shot, row, "encode-verify", width, height)
                refs[shot][row] = got, path, digest(path)
                file = pictures(path)
                first, plain = refs[shot][rows[0]][:2]
                want = dict(STREAM, width=width, height=height, nb_read_packets=len(package["keys"]))
                if row.endswith("-ten"):
                    want.update(profile="Main 10", pix_fmt="yuv420p10le")
                if any(file[k] != v for k, v in want.items()) or Fraction(file["avg_frame_rate"]) != Fraction(str(package["fps"])):
                    raise ValueError(f"{path.name}: {file}, not {want} at {package['fps']} a second")
                if any(got[k] != first[k] for k in SAME) or file["step"] != data["files"][shot].get(rows[0], {}).get("stream", file)["step"]:
                    raise ValueError(f"{path.name}: another device, video or time base than {rows[0]}'s")
                data["files"][shot][row] = checked = dict(stream=file, bytes=got["file_bytes"], drawn=got["drawn"], **{k: got["encoder"][k] for k in ("coded", "equal", "in_strips", "strips")}, sha256=refs[shot][row][2])
                if row != rows[0]:
                    checked["psnr"] = db = likeness(path, plain, path.with_suffix(".psnr"))
                    if db["pictures"] != file["nb_read_packets"] or db["least"] < LEAST_DB:
                        raise ValueError(f"{path.name}: {db}")
                print(height, shot, row, "verified:", json.dumps(checked), f"{time.monotonic() - began:.0f} s", flush=True)

        def sample(shot, row, mode_index):
            with rate.Clocks() as clocks:
                got, path = launch(shot, row, "encode", width, height, mode_index)
            if digest(path) != refs[shot][row][2]:
                raise ValueError(f"{path.name}: not the validated run's file")
            path.unlink()
            return dict(metrics(got), clocks=clocks.over(got))

        if args.verify_only:
            continue
        busy = {}  # untimed, since it asks the driver ten times a second
        for shot in packages:
            for row in rows:
                with movie.engine_samples(True) as seen:
                    got, path = launch(shot, row, "encode", width, height, "load")
                path.unlink()
                start = got["began_ns"] / 1e9
                busy[shot, row] = movie.engine_load(seen, start, start + got["elapsed_ns"] / 1e9)
        samples = {shot: {row: [] for row in rows} for shot in packages}
        for i, block in enumerate(video.schedule(list(packages), rows, args.blocks)):
            for shot, row in block:
                samples[shot][row].append(sample(shot, row, i))
            print(f"{height} block {i} done, {time.monotonic() - began:.0f} s", flush=True)
        for shot in packages:
            data["rows"][shot] = {}
            for row in rows:
                timed = samples[shot][row]
                data["rows"][shot][row] = dict(summary([{k: v for k, v in s.items() if k != "clocks"} for s in timed]),
                                               load=busy[shot, row], samples=timed)
            print(f"{height} {shot}\n" + rate.table([{"row": row, **{
                k: v["median"] if isinstance(v, dict) else ",".join(v) for k, v in d.items() if k not in ("load", "samples")},
                **(d["load"] or {})} for row, d in data["rows"][shot].items()]), flush=True)
        (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"complete, {time.monotonic() - began:.0f} s", flush=True)


if __name__ == "__main__":
    main()
