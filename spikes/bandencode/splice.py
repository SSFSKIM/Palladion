"""Does an HEVC encoder's slice depend on anything outside its own rows, in this picture or an earlier one?

Two synthetic videos hold the same moving picture in one band of rows and different ones everywhere else. Both are
encoded with slices on the band's edges and the same settings. The band's slices then move from the first stream into
the second, byte for byte. In a decoder the band must come out as it did in the first stream: it does only if no motion
vector, interpolation, intra prediction or loop filter of the band read a row outside it. The content invites all of
them: texture crosses the band's edges at up to 24 rows a frame, and continues beyond them in both videos.

    python3 splice.py nvenc OUT             # on an NVIDIA machine: constrained slices, and plain ones as a control
    python3 splice.py x265 OUT              # no GPU: checks this test. x265 keeps vectors inside its slices, so it must
                                            # pass; joined only from mid-video, onto other pixels, it must fail

One pass of `constrained` is evidence for the settings and content it ran, not a guarantee by the encoder.
"""
import argparse
from fractions import Fraction
import json
from pathlib import Path
import subprocess
import sys

import numpy as np

import hevc
from bits import BitReader, split_annexb, unescape

W, H, N, SLICES = 1920, 1024, 90, 4  # 32 rows of 32-pixel blocks: four slices of 256 rows
BAND = 1  # the slice that moves


def texture(seed, height):
    """Smooth enough to be predicted from another place, sharp enough that a wrong place shows."""
    rng = np.random.default_rng(seed)
    noise = rng.integers(0, 256, (height // 4 + 2, W // 4 + 2)).astype(np.float32)
    big = np.kron(noise, np.ones((4, 4), np.float32))[:height + 4, :W + 4]
    return ((big[:-4, :-4] + big[4:, :-4] + big[:-4, 4:] + big[4:, 4:]) / 4).astype(np.uint8)


def frames(which):
    """YUV 4:2:0. Inside the band both videos are equal. Outside it, X carries the band's own texture on, so that a
    search finds good matches there; Y carries another."""
    top, bottom = BAND * H // SLICES, (BAND + 1) * H // SLICES
    long = H + 40 * N
    same, other = texture(1, long), texture(2, long)
    for i in range(N):
        shift = 40 * N // 2 + round(24 * i * (1 if i // 15 % 2 else -1) / 2) + i * 5
        inside = same[shift:shift + H]
        y = inside.copy() if which == "x" else other[shift + 3 * i:shift + 3 * i + H].copy()
        if which != "other":
            y[top:bottom] = inside[top:bottom]
        chroma = 255 - y[::2, ::2]
        yield y, chroma, y[1::2, 1::2] // 2 + 64


def encode(which, encoder, setting, path, ffmpeg):
    if encoder == "nvenc":
        options = dict(constrained=["-constrained-encoding", "1"], plain=[])[setting]
        cmd = [ffmpeg, "-v", "warning", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", f"{W}x{H}", "-r", "30", "-i", "-",
               "-c:v", "hevc_nvenc", "-preset", "p1", "-tune", "hq", "-rc", "constqp", "-qp", "20", "-bf", "0", "-g", "600",
               "-slices", str(SLICES), *options, "-f", "hevc", str(path)]
        proc = subprocess.Popen(cmd, stdin=subprocess.PIPE)
        for planes in frames(which):
            for plane in planes:
                proc.stdin.write(plane.tobytes())
        proc.stdin.close()
        if proc.wait():
            raise RuntimeError(f"{setting}: the encoder refused")
        return
    import av  # its wheel carries x265
    params = f"slices={SLICES}:bframes=0:keyint=600:scenecut=0:qp=20:ref=1:repeat-headers=1:ctu=32:wpp=1:cutree=0:aq-mode=0:log-level=error"
    with av.open(str(path), "w", format="hevc") as out:
        stream = out.add_stream("libx265", rate=30)
        context = stream.codec_context
        context.width, context.height, context.pix_fmt, context.time_base = W, H, "yuv420p", Fraction(1, 30)
        context.options = {"preset": "medium", "x265-params": params}
        for i, planes in enumerate(frames(which)):
            frame = av.VideoFrame.from_ndarray(np.concatenate([p.reshape(-1) for p in planes]).reshape(H * 3 // 2, W), format="yuv420p")
            frame.pts = i
            out.mux(stream.encode(frame))
        out.mux(stream.encode())


def slices(data):
    """[(nal bytes, first row or None)], and each picture's list of slice positions in it."""
    nals, spss, ppss, facts = [], {}, {}, {}
    for nal in split_annexb(data):
        kind = hevc.nal_type_of(nal)
        row = None
        if kind == 33:
            s = hevc.parse_sps(unescape(nal))
            spss[s.get("id", s.get("sps_id", 0))] = s
            facts.update(block=1 << s["log2_ctb"], coded_height=s["height"], tmvp=s["tmvp"], sao=s["sao"])
        elif kind == 34:
            p = hevc.parse_pps(unescape(nal))
            ppss[p.get("id", p.get("pps_id", 0))] = p
            facts.update({k: v for k, v in p.items() if "loop_filter" in k or "deblock" in k})
        elif kind < 32:
            r = BitReader(unescape(nal[:32]), 16)
            first = r.flag()
            if hevc.is_irap(kind):
                r.flag()
            pps = ppss[r.ue()]
            sps = spss[pps["sps_id"]]
            block = 1 << sps["log2_ctb"]
            across, down = -(-sps["width"] // block), -(-sps["height"] // block)
            row = 0
            if not first:
                if pps["dependent_slices"] and r.flag():
                    raise ValueError("dependent slices")
                address = r.u(hevc.ceil_log2(across * down))
                if address % across:
                    raise ValueError("a slice starts inside a row of blocks")
                row = address // across * block
        nals.append((nal, row))
    return nals, facts


def splice(x, y, top, bottom, start):
    def band(nals):
        found = [i for i, (_, row) in enumerate(nals) if row is not None and top <= row < bottom]
        rows = [row for _, row in nals if row is not None]
        if not found or bottom not in rows and bottom != H or top not in rows:
            raise ValueError(f"no slice edges at rows {top} and {bottom}: {sorted(set(rows))}")
        return found
    a, b = band(x), band(y)
    if [x[i][1] for i in a] != [y[i][1] for i in b]:
        raise ValueError("the streams' slices differ in place")
    result = [nal for nal, _ in y]
    skip = len(a) * start // N
    same = sum(x[i][0] == y[j][0] for i, j in zip(a[skip:], b[skip:]))
    for i, j in zip(a[skip:], b[skip:]):
        result[j] = x[i][0]
    return b"".join(b"\0\0\0\1" + n for n in result), len(a) - skip, same


def decode(path, ffmpeg):
    raw = subprocess.run([ffmpeg, "-v", "error", "-i", str(path), "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"],
                         capture_output=True, check=True)
    if raw.stderr:
        raise RuntimeError(raw.stderr.decode()[:500])
    return np.frombuffer(raw.stdout, np.uint8).reshape(N, H * 3 // 2, W)


def rows_of(video, top, bottom):
    luma = video[:, top:bottom]
    chroma = video[:, H:].reshape(len(video), 2, H // 2, W // 2)[:, :, top // 2:bottom // 2]
    return luma, chroma


def differ(a, b, top, bottom):
    report = {}
    for name, p, q in zip(("luma", "chroma"), rows_of(a, top, bottom), rows_of(b, top, bottom)):
        d = np.abs(p.astype(np.int16) - q)
        report[name] = dict(largest=int(d.max()), values=int((d > 0).sum()),
                            first_frame=int(np.argmax(d.reshape(len(d), -1).any(axis=1))) if d.any() else None)
    return report


def trial(encoder, setting, out, ffmpeg):
    top, bottom = BAND * H // SLICES, (BAND + 1) * H // SLICES
    paths = {k: out / f"{encoder}-{setting}-{k}.h265" for k in ("x", "y", "spliced")}
    late = setting == "late"
    start, parsed = N // 2 if late else 0, {}
    for which in "xy":
        encode("other" if late and which == "y" else which, encoder, setting, paths[which], ffmpeg)
        parsed[which], facts = slices(paths[which].read_bytes())
    data, moved, same = splice(parsed["x"], parsed["y"], top, bottom, start)
    paths["spliced"].write_bytes(data)
    x, y, both = (decode(paths[k], ffmpeg) for k in ("x", "y", "spliced"))
    inside = differ(both[start:], x[start:], top, bottom)
    outside = [differ(both, y, a, b) for a, b in ((0, top), (bottom, H)) if a < b]
    exact = not any(r[c]["values"] for r in (inside, *outside) for c in r)
    return dict(encoder=encoder, setting=setting, exact=exact, slices_moved=moved, already_identical=same, band=[top, bottom], band_against_x=inside,
                rest_against_y=outside, stream=facts, bytes={k: p.stat().st_size for k, p in paths.items()})


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("encoder", choices=("nvenc", "x265"))
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    args.output.mkdir()
    results = {}
    for setting in dict(nvenc=("plain", "constrained"), x265=("late", "plain"))[args.encoder]:
        results[setting] = trial(args.encoder, setting, args.output, args.ffmpeg)
        print(json.dumps(results[setting]), flush=True)
    (args.output / "splice.json").write_text(json.dumps(results, indent=2) + "\n")
    control, claim = results.values()
    if control["exact"]:
        sys.exit(f"the {control['setting']} control stayed exact: this run cannot show a dependency")
    print(f"{claim['setting']}: {'exact' if claim['exact'] else 'NOT exact'}")


if __name__ == "__main__":
    main()
