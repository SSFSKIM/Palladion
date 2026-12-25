"""Does an HEVC encoder's slice depend on anything outside its own rows, in this picture or an earlier one?

Two synthetic videos hold the same moving picture in one band of rows and different ones everywhere else. Both are
encoded with slices on the band's edges and the same settings. The band's slices then move from the first stream into
the second, byte for byte. In a decoder the band must come out as it did in the first stream: it does only if no motion
vector, interpolation, intra prediction or loop filter of the band read a row outside it. The content invites all of
them: texture crosses the band's edges at up to 24 rows a frame, and continues beyond them in both videos.

The second question is the one a real use asks: the band as a whole picture in an encoder session of its own, where its
edges are picture edges and an encoder may predict from the padding past them. Its slices get the band's address in
the second stream's pictures, and must decode there as they did in their own session.

    python3 splice.py nvenc OUT             # on an NVIDIA machine
    python3 splice.py x265 OUT              # no GPU: checks these tests on an encoder whose answers are known

One pass of `constrained` is evidence for the settings and content it ran, not a guarantee by the encoder.
"""
import argparse
from fractions import Fraction
import json
import os
from pathlib import Path
import subprocess
import sys

import numpy as np

import hevc
from bits import BitReader, BitWriter, escape, split_annexb, unescape

# Per encoder, in order: what is tried, and what it has to show for the others to mean anything (None: the question).
#   late: joined only from mid-video, onto a band that held other pixels. Must fail.
#   plain, constrained: slices of one picture. x265 keeps vectors inside its slices by itself.
#   own-*: the band from its own session. With flat, still rows at its edges it must work: that checks the join itself.
TRIALS = dict(nvenc={"plain": False, "constrained": None, "own-still": True, "own-plain": False, "own-constrained": None},
              x265={"late": False, "plain": True, "own-still": True, "own-plain": False})

W, H, N, SLICES = 1920, 1024, 90, 4  # 32 rows of 32-pixel blocks: four slices of 256 rows
BAND = 1  # the slice that moves


def texture(seed, height):
    """Smooth enough to be predicted from another place, sharp enough that a wrong place shows."""
    rng = np.random.default_rng(seed)
    noise = rng.integers(0, 256, (height // 4 + 2, W // 4 + 2)).astype(np.float32)
    big = np.kron(noise, np.ones((4, 4), np.float32))[:height + 4, :W + 4]
    return ((big[:-4, :-4] + big[4:, :-4] + big[:-4, 4:] + big[4:, 4:]) / 4).astype(np.uint8)


def frames(which, still=False):
    """YUV 4:2:0. Inside the band both videos are equal. Outside it, X carries the band's own texture on, so that a
    search finds good matches there; Y carries another."""
    top, bottom = BAND * H // SLICES, (BAND + 1) * H // SLICES
    long = H + 40 * N
    same, other = texture(1, long), texture(2, long)
    for i in range(N):
        shift = 40 * N // 2 + round(24 * i * (1 if i // 15 % 2 else -1) / 2) + i * 5
        inside = same[shift:shift + H]
        y = inside.copy() if which == "x" else other[shift + 3 * i:shift + 3 * i + H].copy()
        if still:  # 64 flat rows at each edge of the band, and slow sideways motion between them
            y[top:bottom] = 128
            y[top + 64:bottom - 64] = np.roll(same[top + 64:bottom - 64], i, axis=1)
        elif which != "other":
            y[top:bottom] = inside[top:bottom]
        chroma = 255 - y[::2, ::2]
        yield y, chroma, y[1::2, 1::2] // 2 + 64


def driver_library():
    listing = subprocess.run(["/sbin/ldconfig", "-p"], capture_output=True, text=True, check=True).stdout
    return next(line.split("=> ")[1] for line in listing.splitlines() if "libnvidia-encode.so.1 " in line and "x86-64" in line)


def wrapper(out):
    """constrain.c, built once per output folder."""
    folder = out / "constrain"
    if not folder.exists():
        folder.mkdir()
        root = Path(os.environ["PALLADION_DEPS"])
        header = next(root.rglob("ffnvcodec/nvEncodeAPI.h"))
        subprocess.run(["cc", "-O2", "-Wall", "-shared", "-fPIC", f"-I{header.parent.parent}", "-o", folder / "libnvidia-encode.so.1",
                        Path(__file__).with_name("constrain.c"), "-ldl"], check=True)
    return folder


def encode(which, encoder, setting, path, ffmpeg):
    own = which == "own"
    height, count = (H // SLICES, 1) if own else (H, SLICES)

    def source():
        if not own:
            return frames(which)
        top, bottom = BAND * H // SLICES, (BAND + 1) * H // SLICES
        return ((y[top:bottom], u[top // 2:bottom // 2], v[top // 2:bottom // 2]) for y, u, v in frames("x", setting == "own-still"))

    # The picture a strip is joined into is constrained too: its own slices must not look into the strip.
    write(source(), encoder, not (setting == "plain" or own and setting == "own-plain"), height, count, 600, path, ffmpeg)


def write(source, encoder, constrained, height, count, gop, path, ffmpeg):
    """YUV planes to an HEVC stream of `count` slices a picture. x265 has no constrained mode."""
    if encoder == "nvenc":
        options, env = ["-constrained-encoding", "1"] if constrained else [], dict(os.environ)
        if constrained:
            env.update(BAND_REAL_NVENC=driver_library(), LD_LIBRARY_PATH=os.pathsep.join(
                filter(None, [str(wrapper(path.parent)), env.get("LD_LIBRARY_PATH")])))
        cmd = [ffmpeg, "-v", "warning", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", f"{W}x{height}", "-r", "30", "-i", "-",
               "-c:v", "hevc_nvenc", "-preset", "p1", "-tune", "hq", "-rc", "constqp", "-qp", "20", "-bf", "0", "-g", str(gop),
               "-slices", str(count), *options, "-f", "hevc", str(path)]
        proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, env=env)
        for planes in source:
            for plane in planes:
                proc.stdin.write(plane.tobytes())
        proc.stdin.close()
        if proc.wait():
            raise RuntimeError(f"{path.name}: the encoder refused")
        return
    import av  # its wheel carries x265
    params = f"slices={count}:bframes=0:keyint={gop}:min-keyint={gop}:open-gop=0:scenecut=0:qp=20:ref=1:repeat-headers=1:ctu=32:wpp=1:cutree=0:aq-mode=0:log-level=error"
    with av.open(str(path), "w", format="hevc") as out:
        stream = out.add_stream("libx265", rate=30)
        context = stream.codec_context
        context.width, context.height, context.pix_fmt, context.time_base = W, height, "yuv420p", Fraction(1, 30)
        context.options = {"preset": "medium", "x265-params": params}
        for i, planes in enumerate(source):
            frame = av.VideoFrame.from_ndarray(np.concatenate([p.reshape(-1) for p in planes]).reshape(height * 3 // 2, W), format="yuv420p")
            frame.pts = i
            out.mux(stream.encode(frame))
        out.mux(stream.encode())


class Reader(BitReader):
    """Remembers where flags were read: the loop filter's is the last one in the headers accepted here."""
    flags = []

    def flag(self):
        Reader.flags.append(self.pos)
        return super().flag()


def slices(data):
    """[(nal bytes, first row or None)], and each picture's list of slice positions in it."""
    nals, spss, ppss, facts = [], {}, {}, dict(spss={}, ppss={})
    spss, ppss = facts["spss"], facts["ppss"]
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
            Reader.flags, plain_reader = [], hevc.BitReader
            hevc.BitReader = Reader
            try:
                hevc.parse_slice_header(unescape(nal), spss, ppss)
            finally:
                hevc.BitReader = plain_reader
            if facts.get("loop_filter_across_slices"):
                flag = BitReader(unescape(nal[:64]), Reader.flags[-1]).flag()
                facts["slices_filtered_across_edges"] = facts.get("slices_filtered_across_edges", 0) + flag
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
        if not found:
            raise ValueError(f"no slice starts in rows {top} to {bottom}")
        return found
    a, b = band(x), band(y)
    rows = {row for _, row in y if row is not None}
    if top not in rows or bottom not in rows:
        raise ValueError(f"no slice edges at rows {top} and {bottom}: {sorted(rows)}")
    if [x[i][1] for i in a] != [y[i][1] for i in b]:
        raise ValueError("the streams' slices differ in place")
    result = [nal for nal, _ in y]
    skip = len(a) * start // N
    same = sum(x[i][0] == y[j][0] for i, j in zip(a[skip:], b[skip:]))
    for i, j in zip(a[skip:], b[skip:]):
        result[j] = x[i][0]
    return b"".join(b"\0\0\0\1" + n for n in result), len(a) - skip, same


def readdress(nal, own, whole, row):
    """A slice that was a whole picture, as the slice of `whole`'s picture that starts at `row`, unfiltered at its edges."""
    first = row == 0
    rbsp = unescape(nal)
    Reader.flags, plain_reader = [], hevc.BitReader
    hevc.BitReader = Reader
    try:
        info = hevc.parse_slice_header(rbsp, own["spss"], own["ppss"])
    finally:
        hevc.BitReader = plain_reader
    pps_own, (pps_id, pps) = own["ppss"][info.pps_id], next(iter(whole["ppss"].items()))
    sps_own, sps = own["spss"][pps_own["sps_id"]], whole["spss"][pps["sps_id"]]
    for a, b, free in ((sps_own, sps, ("width", "height")), (pps_own, pps, ("loop_filter_across_slices",))):
        changed = [k for k in b if a.get(k) != b[k] and k not in free and not k.endswith(("_pos", "_end", "_start"))]
        if changed:
            raise ValueError(f"the strip's parameter sets differ in {changed}")
    if not info.first or info.dependent or pps_own["deblock_disabled"] or pps_own["deblock_override_enabled"]:
        raise ValueError("a slice header this test does not handle")
    r, w = BitReader(rbsp, 16), BitWriter()
    w.copy_bits(rbsp, 0, 16)
    r.flag()
    w.flag(first)
    if hevc.is_irap(info.nal_type):
        w.flag(r.flag())
    r.ue()
    w.ue(pps_id)
    if not first:
        if pps["dependent_slices"]:
            w.flag(0)
        block = 1 << sps["log2_ctb"]
        across, down = -(-sps["width"] // block), -(-sps["height"] // block)
        w.u(hevc.ceil_log2(across * down), row // block * across)
    at = r.pos
    if pps_own["loop_filter_across_slices"]:
        w.copy_bits(rbsp, at, Reader.flags[-1])
        at = Reader.flags[-1] + 1
        if pps["loop_filter_across_slices"]:
            w.flag(0)
        w.copy_bits(rbsp, at, info.hdr_end)
    elif pps["loop_filter_across_slices"]:
        raise ValueError("no place known for the loop filter's flag")
    else:
        w.copy_bits(rbsp, at, info.hdr_end)
    w.trailing()  # byte_alignment() has the same bits
    return escape(w.getvalue() + rbsp[info.data_start:])


def decode(path, ffmpeg, height=H):
    raw = subprocess.run([ffmpeg, "-v", "error", "-i", str(path), "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"],
                         capture_output=True, check=True)
    if raw.stderr:
        raise RuntimeError(raw.stderr.decode()[:500])
    return np.frombuffer(raw.stdout, np.uint8).reshape(-1, height * 3 // 2, W)


def rows_of(video, top, bottom):
    height = video.shape[1] * 2 // 3
    luma = video[:, top:bottom]
    chroma = video[:, height:].reshape(len(video), 2, height // 2, W // 2)[:, :, top // 2:bottom // 2]
    return luma, chroma


def differ(a, b, top, bottom, shift=0):
    report = {}
    for name, p, q in zip(("luma", "chroma"), rows_of(a, top, bottom), rows_of(b, top - shift, bottom - shift)):
        d = np.abs(p.astype(np.int16) - q)
        report[name] = dict(largest=int(d.max()), values=int((d > 0).sum()))
        if d.any():
            # An error at an edge is a filter's. Motion's starts there and spreads in later frames.
            frame = int(np.argmax(d.reshape(len(d), -1).any(axis=1)))
            rows = np.flatnonzero(d[frame].reshape(-1, *d.shape[-2:]).any(axis=(0, 2)))
            report[name].update(first_frame=frame, largest_in_it=int(d[frame].max()), rows_in_it=[int(rows[0]), int(rows[-1])],
                                rows_wrong_in_it=len(rows), of_rows=d.shape[-2])
    return report


def trial(encoder, setting, out, ffmpeg):
    top, bottom = BAND * H // SLICES, (BAND + 1) * H // SLICES
    paths = {k: out / f"{encoder}-{setting}-{k}.h265" for k in ("x", "y", "spliced")}
    late, own = setting == "late", setting.startswith("own")
    start, parsed, sets = N // 2 if late else 0, {}, {}
    for which in "xy":
        content = "own" if own and which == "x" else "other" if (late or own) and which == "y" else which
        encode(content, encoder, setting, paths[which], ffmpeg)
        parsed[which], sets[which] = slices(paths[which].read_bytes())
    facts = {k: v for k, v in sets["y"].items() if k not in ("spss", "ppss")}
    if own:
        parsed["x"] = [(nal, None) if row is None else (readdress(nal, sets["x"], sets["y"], top), top) for nal, row in parsed["x"]]
    data, moved, same = splice(parsed["x"], parsed["y"], top, bottom, start)
    paths["spliced"].write_bytes(data)
    x = decode(paths["x"], ffmpeg, H // SLICES if own else H)
    y, both = (decode(paths[k], ffmpeg) for k in ("y", "spliced"))
    inside = differ(both[start:], x[start:], top, bottom, shift=top if own else 0)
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
    for setting in TRIALS[args.encoder]:
        try:
            results[setting] = trial(args.encoder, setting, args.output, args.ffmpeg)
        except (ValueError, RuntimeError, subprocess.CalledProcessError, hevc.Unsupported) as error:
            results[setting] = dict(encoder=args.encoder, setting=setting, exact=None, error=repr(error)[:600])
        print(json.dumps(results[setting]), flush=True)
        (args.output / "splice.json").write_text(json.dumps(results, indent=2) + "\n")
    wrong = []
    for setting, needed in TRIALS[args.encoder].items():
        exact = results[setting]["exact"]
        words = {True: "exact", False: "NOT exact", None: "did not run"}[exact]
        print(f"{setting:16} {words:12} " + ("<- the question" if needed is None else "as it has to be" if exact == needed else "CONTROL WRONG"))
        if needed is not None and exact != needed:
            wrong.append(setting)
    if wrong:
        sys.exit(f"controls {wrong} are not as they have to be: read nothing into the results they guard")


if __name__ == "__main__":
    main()
