"""Offline falsifier for trusted stock Noto recap encodes. No rendering or publication.

Usage: recap_splice.py FIRST.mp4 EDIT.mp4 SUFFIX.mp4 FIRST_PACK.mp4 EDIT_PACK.mp4 NEW_DIR
See 2026-12-20-recap-template.md. Fixed 1080p30 Main IP only; not a general MP4 reader.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys


def need(ok, why):
    if not ok:
        raise ValueError(why)


def tool(exe, *args, data=b""):
    p = subprocess.run([Path(os.environ["PALLADION_INSTALL"]) / "bin" / exe,
                        "-v", "error", *args], input=data, capture_output=True)
    need(not p.returncode and not p.stderr, (exe, p.returncode, p.stderr[:500]))
    return p.stdout


def pictures(path, *, seek=None, count=None):
    # Passthrough: never synthesize a frame to fill a gap. Check timestamps separately.
    args = ["-ss", str(seek)] if seek is not None else []
    src = ["-i", path] if isinstance(path, Path) else ["-f", "hevc", "-i", "pipe:0"]
    limit = ["-frames:v", str(count)] if count is not None else []
    out = tool("ffmpeg", "-xerror", "-threads", "1", *args, *src, "-map", "0:v:0",
               *limit, "-fps_mode", "passthrough", "-pix_fmt", "yuv420p",
               "-f", "framehash", "-hash", "sha256", "-",
               data=b"" if isinstance(path, Path) else path)
    rows = [s.split(",") for s in out.decode().splitlines() if s and not s.startswith("#")]
    need(rows and all(int(r[4]) == 3110400 and re.fullmatch("[0-9a-f]{64}", r[5].strip())
                      for r in rows), "missing or wrong-sized decoded pictures")
    return [r[5].strip() for r in rows]


def compare(got, expected, label):
    need(len(got) == len(expected), (label, "length", len(got), len(expected)))
    for i, (a, b) in enumerate(zip(got, expected)):
        need(a == b, (label, "different decoded picture", i, a, b))


def keys(path, indices, profile):
    d = json.loads(Path(str(path) + ".json").read_bytes())
    need(d["format"] == "palladion.encode/0" and d["sink"] == "hardware"
         and (d["width"], d["height"], d["rate"]) == (1920, 1080, "30/1"), path)
    for field in ("render_epoch", "preset_key"):
        need(profile.setdefault(field, d[field]) == d[field] and re.fullmatch("[0-9a-f]{64}", d[field]), field)
    rows = d["frames"]
    need([r["frame"] for r in rows] == indices, (path, "wrong source positions"))
    need(all(r["source"] in ("rendered", "reused") and re.fullmatch("[0-9a-f]{64}", r["render_key"])
             for r in rows), (path, "unexpected cache or missing key"))
    return [r["render_key"] for r in rows]


def probe(path, n, profile):
    result = json.loads(tool("ffprobe", "-show_packets", "-show_streams", "-show_data_hash", "sha256",
                             "-of", "json", path))
    s, = result["streams"]
    required = dict(codec_name="hevc", codec_tag_string="hvc1", profile="Main", width=1920, height=1080,
                    pix_fmt="yuv420p", has_b_frames=0, time_base="1/30", duration_ts=n,
                    color_range="tv", color_space="bt709", color_primaries="bt709",
                    color_transfer="iec61966-2-1", chroma_location="center")
    for field, value in required.items():
        need(s.get(field) == value, (path, field, s.get(field), value))
    hvcc = s["extradata_hash"]
    need(hvcc == profile.setdefault("hvcC", hvcc), (path, "different decoder config"))
    packets = result["packets"]
    need(len(packets) == n, (path, "packet count"))
    for i, p in enumerate(packets):
        need(p["pts"] == p["dts"] == i and p["duration"] == 1
             and ("K" in p["flags"]) == (i % 60 == 0) and "D" not in p["flags"],
             (path, "unexpected clock/sync", i))
    with path.open("rb") as f:
        print(path.name, n, path.stat().st_size, hashlib.file_digest(f, "sha256").hexdigest())


def unit(path, start, length, oracle, profile):
    # Only integer-second, sync-aligned entries. Validate extraction by isolated decode.
    need(start % 60 == 0, start)
    buf = tool("ffmpeg", "-xerror", "-ss", str(start // 30), "-i", path, "-map", "0:v:0",
               "-c:v", "copy", "-frames:v", str(length), "-bsf:v", "hevc_mp4toannexb",
               "-f", "hevc", "pipe:1")
    headers, pictures_seen = {}, 0
    # Reject unfamiliar syntax rather than trying to fix it. Single layer, no SEI or EOS.
    preamble, *nals = re.split(rb"\x00\x00+\x01", buf)
    need(not preamble, "not Annex B")
    for nal in nals:
        need(len(nal) >= 3 and not (nal[0] & 129) and nal[1] == 1, "NAL header")
        kind = nal[0] >> 1
        if kind in (32, 33, 34):
            need(not pictures_seen and kind not in headers, "parameter set change")
            headers[kind] = nal
        elif kind != 35:  # AUD
            first = bool(nal[2] & 128)
            need(first or pictures_seen, "orphan slice")
            number = pictures_seen if first else pictures_seen - 1
            need(kind in ((19, 20) if number == 0 else (0, 1)), ("not IDR then TRAIL", kind, number))
            pictures_seen += first
    need(pictures_seen == length and set(headers) == {32, 33, 34}
         and headers == profile.setdefault("headers", headers), (path, start, "incompatible unit"))
    compare(pictures(buf), oracle, (path, start, "isolated"))
    return buf


def close(path, units, expected, profile):
    # Stock cpp/media/src/mux.cpp + video.cpp arguments, except never overwrite.
    data = b"".join(units)
    tool("ffmpeg", "-n", "-xerror", "-f", "hevc", "-r", "30/1", "-i", "pipe:0", "-c:v", "copy",
         "-bsf:v", "setts=pts=DTS,hevc_metadata=colour_primaries=1:transfer_characteristics=13:"
         "matrix_coefficients=1:video_full_range_flag=0:chroma_sample_loc_type=1",
         "-video_track_timescale", "30", "-tag:v", "hvc1", "-color_primaries", "bt709",
         "-color_trc", "iec61966-2-1", "-colorspace", "bt709", "-color_range", "tv",
         "-chroma_sample_location", "center", "-movflags", "+faststart", "-f", "mp4", path, data=data)
    probe(path, 1439, profile)
    compare(pictures(path), expected, (path, "continuous"))
    # Seek anew in reverse order to every sync and inside the final short unit.
    for sec in [47, *range(46, -1, -2)]:
        i = 30 * sec
        end = min(i + 61, 1439)
        compare(pictures(path, seek=sec, count=end-i), expected[i:end], (path, "seek", i))


def main(first, edit, suffix, original_pack, revision_pack, out):
    profile = {}
    a, b = [keys(p, list(range(1439)), profile) for p in (first, edit)]
    need(a[:677] == b[:677] and all(x != y for x, y in zip(a[677:], b[677:])), "not the recap edit")
    need(keys(suffix, list(range(660, 1439)), profile) == b[660:], "stale suffix")
    out.mkdir()
    for p, n in ((first, 1439), (edit, 1439), (suffix, 779)):
        probe(p, n, profile)
    old, new = pictures(first), pictures(edit)
    need(len(old) == len(new) == 1439, "cold decode count")
    compare(old[:660], new[:660], "old prefix vs cold edit")
    compare(pictures(suffix), new[660:], "fresh restart at 660 vs cold edit")
    initial = [unit(first, i, 60, old[i:i+60], profile) for i in range(0, 660, 60)]
    rest = [unit(suffix, i-660, min(60, 1439-i), new[i:i+60], profile) for i in range(660, 1439, 60)]
    close(out / "prefix-only.mp4", initial + rest, new, profile)
    print("PASS: prefix-only vs cold edit", flush=True)

    need(all(len(set(k[1114:])) == 1 for k in (a, b)), "hold changed")
    for p, k, start in ((original_pack, a, 0), (revision_pack, b, 660)):
        indices = [*range(start, 1200), *range(1380, 1439)]
        need(keys(p, indices, profile) == [k[i] for i in indices], (p, "stale pack"))
        probe(p, len(indices), profile)
    need(old[1140:1200] != new[1140:1200], "wrong-version control indistinguishable")
    prefix = []
    for pack, start, oracle, name in ((original_pack, 0, old, "original"), (revision_pack, 660, new, "revision")):
        for i in range(1200, 1380, 60):
            compare(oracle[1140:1200], oracle[i:i+60], (name, "not periodic", i))
        compare(pictures(pack), oracle[start:1200] + oracle[1380:], (name, "packed vs cold"))
        units = [unit(pack, i-start, 60, oracle[i:i+60], profile) for i in range(start, 1200, 60)]
        tail = unit(pack, 1200-start, 59, oracle[1380:], profile)
        sequence = prefix + units + [units[-1]] * 3 + [tail]
        close(out / (name + ".mp4"), sequence, oracle, profile)
        prefix = sequence[:11]
    print("PASS: 2 x 1439 decoded positions vs cold, including joins, tail and seeks")


if __name__ == "__main__":
    main(*(Path(arg).resolve() for arg in sys.argv[1:]))
