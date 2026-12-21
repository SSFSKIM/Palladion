"""Assemble a private lossless chapter from one real edit. No GPU or elapsed costs."""
import argparse
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

from . import masters, ripple

PROJECT = "calcab-u6c01-accumulation"
CUT = 12


def _require(ok, message):
    if not ok:
        raise ValueError(message)


def stamps_ms(packets, base, *, video):
    """Preserve the source PTS, not a nominal grid or a sum of rounded durations."""
    tick = 1000 * Fraction(base)
    if video:
        packets = sorted(packets, key=lambda p: p["pts"])
    stamps = [p["pts"] for p in packets]
    _require(stamps and stamps[0] >= 0 and all(y > x for x, y in zip(stamps, stamps[1:])), "invalid source PTS")
    stamps.append(stamps[-1]+packets[-1]["duration"])
    rounded = [int(t*tick + Fraction(1, 2)) for t in stamps]
    # AAC packet starts one sample apart at cuts can round to one ms.
    # Preserve all of them, in order, without inventing a later timestamp.
    _require(rounded[-1] > rounded[-2] and all(y > x or (not video and y == x)
             for x, y in zip(rounded, rounded[1:])), "ambiguous ms clock")
    return rounded[:-1], rounded[-1]


def pictures(path, fmt):
    cmd = ["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "2", "-filter_threads", "1",
           "-hwaccel", "none", "-f", fmt, "-i", path, "-map", "0:v:0", "-fps_mode", "passthrough",
           "-vf", "settb=1/30,setpts=N", "-pix_fmt", "+yuv420p", "-threads", "1", "-f", "rawvideo", "-"]
    size = 1920*1080*3//2
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        while raw := proc.stdout.read(size):
            _require(len(raw) == size, "partial picture")
            yield raw
        _require(proc.wait() == 0, "decode failed")


def encode(path, frames):
    # A new encoder per part, *not* a trim of a dependent sequence.
    cmd = ["ffmpeg", "-v", "error", "-nostdin", "-n", "-f", "rawvideo", "-pixel_format", "yuv420p",
           "-video_size", "1920x1080", "-framerate", "30", "-i", "pipe:0", "-map", "0:v:0",
           "-c:v", "ffv1", "-level", "3", "-threads", "1", "-g", "12", "-pix_fmt", "yuv420p",
           "-f", "matroska", path]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE) as proc:
        with proc.stdin as pipe:
            for frame in frames:
                pipe.write(frame)
        _require(proc.wait() == 0, "part encode failed")


def prepare(frames, units, digest, directory, bank, writer=encode):
    """Read every input position to check the plan; only pass fresh parts to the writer."""
    directory.mkdir()
    stream = iter(frames)
    h = hashlib.sha256()
    outputs = {}
    end = 0
    for start, n, source in units:
        _require(start == end and 1 <= n <= CUT, "invalid part")
        end += n
        fresh = []
        for _ in range(n):
            frame = next(stream, None)
            _require(frame is not None, "missing picture")
            h.update(hashlib.sha256(frame).digest())
            if source is None:
                fresh.append(frame)
        if fresh:
            path = directory/f"{start}.mkv"
            writer(path, fresh)
        else:
            path = bank[source]
        outputs[start] = path
    _require(next(stream, None) is None and h.hexdigest() == digest, "different decoded input")
    return outputs


def _inspect(path, fmt):
    fields = ("packet=stream_index,pts,dts,duration,flags,data_hash:format=duration:"
              "stream=index,codec_name,codec_type,time_base,width,height,pix_fmt,channels,sample_rate,"
              "color_range,color_space,color_transfer,color_primaries,extradata_hash:stream_tags=duration")
    result = subprocess.run(["ffprobe", "-v", "error", "-f", fmt, "-show_packets", "-show_streams", "-show_format",
                             "-show_entries", fields, "-show_data_hash", "sha256", "-of", "json", path],
                            check=True, capture_output=True)
    _require(not result.stderr, "invalid input")
    data = json.loads(result.stdout)
    video, = [s for s in data["streams"] if s["codec_type"] == "video"]
    audio, = [s for s in data["streams"] if s["codec_type"] == "audio"]
    _require(len(data["streams"]) == 2, "extra stream")
    return dict(video=video, audio=audio, duration=data["format"]["duration"],
                vp=[p for p in data["packets"] if p["stream_index"] == video["index"]],
                ap=[p for p in data["packets"] if p["stream_index"] == audio["index"]])


def check_mux(before, after, units):
    v, a = after["video"], after["audio"]
    _require((v["codec_name"], v["width"], v["height"], v["pix_fmt"]) == ("ffv1", 1920, 1080, "yuv420p"),
             "wrong video format")
    # This FFV1 path marks planar YUV as limited, even if the H.264
    # source is untagged. Report that change; only sample equality is tested.
    ranges = [before["video"].get("color_range"), v.get("color_range")]
    _require(ranges[0] == ranges[1] or ranges == [None, "tv"], "different range")
    _require(all(v.get(k) == before["video"].get(k) for k in
                 ("color_space", "color_transfer", "color_primaries")), "changed colour tags")
    _require(a["codec_name"] == "aac" and all(a[k] == before["audio"][k]
             for k in ("channels", "sample_rate", "extradata_hash")), "changed AAC configuration")
    _require(v["time_base"] == a["time_base"] == "1/1000", "not on the Matroska ms clock")
    pts, end = stamps_ms(before["vp"], before["video"]["time_base"], video=True)
    sound, tail = stamps_ms(before["ap"], before["audio"]["time_base"], video=False)
    _require(len(pts) == sum(n for _, n, _ in units), "wrong video length")
    for expected, packets in ((pts, after["vp"]), (sound, after["ap"])):
        _require([(t, t) for t in expected] == [(p["pts"], p["dts"]) for p in packets], "wrong output clock")
    _require([p["data_hash"] for p in before["ap"]] == [p["data_hash"] for p in after["ap"]], "AAC changed")
    _require([i for i, p in enumerate(after["vp"]) if "K" in p["flags"]] ==
             [i for i, _, _ in units], "wrong reset positions")
    _require(1000*Fraction(after["duration"]) == max(end, tail), "wrong output end")
    # The pinned Matroska muxer writes the absolute track end here,
    # not the duration of its last nominal-rate packet.
    for stream, expected in ((v, end), (a, tail)):
        hours, minutes, seconds = stream.get("tags", {}).get("DURATION", "").split(":")
        actual = 3600*int(hours)+60*int(minutes)+Fraction(seconds)
        _require(1000*actual == expected, "wrong track end")
    return dict(positions=len(pts), audio_packets=len(sound), audio_ties=len(sound)-len(set(sound)),
                first_ms=pts[0], end_ms=max(end, tail), range_tags=ranges)


def _pcm(path, fmt):
    cmd = ["ffmpeg", "-v", "error", "-xerror", "-nostdin", "-threads", "1", "-f", fmt, "-i", path,
           # Mux clocks are checked separately; the byte pipe has no PTS.
           "-map", "0:a:0", "-af", "asetpts=N/SR/TB", "-c:a", "pcm_s16le", "-f", "s16le", "-"]
    h, size = hashlib.sha256(), 0
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        while raw := proc.stdout.read(1 << 20):
            h.update(raw)
            size += len(raw)
        _require(proc.wait() == 0 and size > 0, "audio decode failed")
    return dict(sha256=h.hexdigest(), bytes=size)


def playlist(units, files):
    lines = []
    for start, count, _ in units:
        path = str(files[start].absolute())
        _require(not any(c in path for c in "\r\n\t"), "ambiguous part path")
        lines.append(f"{count}\t{path}\n")
    return "".join(lines)


def recipes(original, revised, row, directory, *, cut=CUT, writer=encode):
    """One complete old bank, two fresh sets and three joins."""
    a, b = row["before"], row["final"]
    donor = [(i, min(cut, len(a)-i), None) for i in range(0, len(a), cut)]
    bank = prepare(pictures(original, "mov"), donor, row["digests"][0], directory/"original", {}, writer)
    old_bytes = sum(p.stat().st_size for p in bank.values())
    for mode in ("rephase", "contiguous", "fixed"):
        if mode == "contiguous":
            units = ripple.contiguous(a, b, cut, units)
            files = {i: files[i] if source is None else bank[source] for i, _, source in units}
        else:
            units = ripple.plan(a, b, cut, mode)
            files = prepare(pictures(revised, "mov"), units, row["digests"][1], directory/mode, bank, writer)
        stats = ripple.account(a, b, cut, units)
        stats.update(original_parts=len(donor), original_positions=len(a), original_bytes=old_bytes,
                     fresh_bytes=sum(files[i].stat().st_size for i, _, src in units if src is None),
                     copy_bytes=sum(files[i].stat().st_size for i, _, src in units if src is not None))
        yield mode, units, files, stats


def assemble(joiner, revised, row, output, units, files):
    subprocess.run([joiner, revised, output], input=playlist(units, files), text=True,
                   stdout=subprocess.DEVNULL, check=True)
    result = check_mux(_inspect(revised, "mov"), _inspect(output, "matroska"), units)
    frames = [hashlib.sha256(raw).digest() for raw in pictures(output, "matroska")]
    digest = hashlib.sha256(b"".join(frames)).hexdigest()
    _require(len(frames) == result["positions"] and row["digests"][1] == digest, "different output pictures")
    audio = _pcm(output, "matroska")
    _require(audio == _pcm(revised, "mov"), "different decoded soundtrack")
    return dict(result, decoded_sha256=digest, audio=audio, file_bytes=output.stat().st_size)


def run(original, revised, joiner, scratch):
    source, = (s for s in ripple.selection() if s["project"] == PROJECT)
    for path, key in ((original, "before"), (revised, "final")):
        with path.open("rb") as f:
            _require(hashlib.file_digest(f, "sha256").hexdigest() == source[key]["sha256"], "wrong reference")
    row, = (r for r in ripple.load() if r["project"] == PROJECT)
    results = []
    with tempfile.TemporaryDirectory(dir=scratch) as tmp:
        root = Path(tmp)
        for mode, units, files, work in recipes(original, revised, row, root):
            output = assemble(joiner, revised, row, root/f"{mode}.mkv", units, files)
            results.append(dict(project=PROJECT, cut=CUT, mode=mode, work=work, output=output))
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("joiner", type=Path)
    parser.add_argument("scratch", type=Path)
    args = parser.parse_args()
    directory = args.reference/PROJECT/"source"
    print(json.dumps(run(directory/masters.ORIGINAL, directory/masters.REPAIR,
                         args.joiner.absolute(), args.scratch), indent=2))
