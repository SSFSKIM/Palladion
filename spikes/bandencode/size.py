"""What do constrained strips cost in file size at equal quality, and does a border show?

Each video is rendered once on today's renderer and kept losslessly as the YUV 4:2:0 every encoder then gets. It is
encoded whole at three QPs, as one session with constrained slices, and as fixed strips from a session each. The whole
picture's sizes at three qualities give the size it needs for the strips' quality. The strips are joined into one
stream, which must decode to the strips' own pixels, and is what the look at the borders uses.

The rows that differ from the frame before are recorded on the way: how much of each cut would have to be encoded.

    python3 size.py OUT                                   # L4: the four videos and a slow pan, untimed
    python3 size.py OUT --synthetic --codec mpeg4         # no GPU: checks this program, not an encoder

Settings are the shipped sink's: P1, high quality, constant QP 20, I and P pictures, a key frame every two seconds
(`keys-2` and `keys-4`: every second and every half).
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import math
import os
from pathlib import Path
import subprocess
import sys

import numpy as np

import hevc
from bits import split_annexb
import splice

ROOT = Path(__file__).resolve().parents[2]
CUTS = (2, 4, 8)
QPS = (18, 20, 22)
BLOCK = 32
PAN = 240


def cut(height, count):
    """Strips of whole block rows, the taller ones first: [(top, bottom)] in pixels."""
    blocks = -(-height // BLOCK)
    result, at = [], 0
    for i in range(count):
        n = blocks // count + (i < blocks % count)
        result.append((at * BLOCK, min(height, (at + n) * BLOCK)))
        at += n
    return result


def pipe(cmd, **more):
    return subprocess.Popen([str(c) for c in cmd], **more)


def finish(proc, what):
    if proc.wait():
        raise RuntimeError(f"{what} failed with {proc.returncode}")


def keep(frames, width, height, fps, path, ffmpeg):
    """RGBA frames to a lossless file. Returns, for each frame, which block rows differ from the frame before."""
    proc = pipe([ffmpeg, "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", f"{width}x{height}", "-r", fps, "-i", "-",
                 "-vf", "scale=out_color_matrix=bt709:out_range=limited:flags=accurate_rnd+full_chroma_int,format=yuv420p",
                 "-c:v", "ffv1", "-level", "3", "-slices", "16", "-threads", "16", path], stdin=subprocess.PIPE)
    masks, last = [], None
    for data in frames:
        now = np.frombuffer(data, np.uint64).reshape(height, width // 2)
        rows = np.ones(height, bool) if last is None else (now != last).any(axis=1)
        masks.append([bool(rows[i:i + BLOCK].any()) for i in range(0, height, BLOCK)])
        last = now
        proc.stdin.write(data)
    proc.stdin.close()
    finish(proc, f"keeping {path.name}")
    return np.array(masks)


def rendered(shot, count, width, height, out, first=0):
    """RGBA frames from today's renderer, through a pipe."""
    import rate
    import video
    read, write = os.pipe()
    result = out / f"{shot['path'].stem}-{height}-{first}.json"
    with result.with_suffix(".log").open("x") as log:
        proc = pipe([video.BUILD / "bin/pld-source-legacy", shot["path"], result, first, count, width, height, 1, "verify", "reuse", f"write:{write}"],
                    env=rate.environment(False, out), stdout=log, stderr=subprocess.STDOUT, pass_fds=(write,))
    os.close(write)
    with open(read, "rb", buffering=1 << 20) as source:
        for _ in range(count):
            data = source.read(width * height * 4)
            if len(data) != width * height * 4:
                raise RuntimeError(f"the renderer stopped: {result.with_suffix('.log').read_text()[-500:]}")
            yield data
    finish(proc, "the renderer")


def encode(source, gop, rows, qp, constrained, slices, path, ffmpeg, codec):
    top, bottom = rows
    options, env = [], dict(os.environ)
    if codec == "nvenc":
        options = ["-c:v", "hevc_nvenc", "-preset", "p1", "-tune", "hq", "-rc", "constqp", "-qp", qp, "-rc-lookahead", "0",
                   "-split_encode_mode", "disabled"]  # one slice a picture at 4K too
        if slices > 1:
            options += ["-slices", slices]
        if constrained:
            options += ["-constrained-encoding", "1"]
            env.update(BAND_REAL_NVENC=splice.driver_library(), LD_LIBRARY_PATH=os.pathsep.join(
                filter(None, [str(splice.wrapper(path.parent)), env.get("LD_LIBRARY_PATH")])))
        options += ["-f", "hevc"]
    else:
        options = ["-c:v", codec, "-qscale:v", qp - 14, "-f", "nut"]
    with path.with_suffix(".log").open("w") as log:
        subprocess.run([str(c) for c in (ffmpeg, "-v", "warning", "-y", "-i", source, "-vf", f"crop=iw:{bottom - top}:0:{top}",
                                         *options[:2], "-bf", "0", "-g", gop, *options[2:], path)],
                       env=env, stderr=log, check=True)


def error(path, source, rows, width, height, ffmpeg):
    """Mean squared error of Y, U and V over the video, and each frame's of Y. Not FFmpeg's psnr filter: it converts
    the colours of one input first when the two files' tags differ."""
    top, bottom = rows
    result, q = [], width * height
    for got, want in zip(decoded(path, width, bottom - top, ffmpeg), decoded(source, width, height, ffmpeg), strict=True):
        n, frame, at = width * (bottom - top), [], 0
        for size, first in ((n, width * top), (n // 4, q + width * top // 4), (n // 4, q + q // 4 + width * top // 4)):
            d = (got[at:at + size].astype(np.int16) - want[first:first + size]).astype(np.float32)
            frame.append(float(np.dot(d, d)) / size)
            at += size
        result.append(frame)
    values = np.array(result)
    return values.mean(axis=0), values[:, 0]


def psnr(mse):
    return 10 * math.log10(255 ** 2 / mse) if mse else math.inf


def picture_bytes(path, slices):
    """Bytes of each picture's slices, and of everything else."""
    sizes, rest = [], 0
    for nal in split_annexb(path.read_bytes()):
        if hevc.nal_type_of(nal) < 32:
            sizes.append(len(nal) + 4)
        else:
            rest += len(nal) + 4
    if len(sizes) % slices:
        raise ValueError(f"{path.name}: {len(sizes)} slices do not make pictures of {slices}")
    return np.array(sizes).reshape(-1, slices).sum(axis=1), rest


def join(strips, whole, rows, path):
    """One stream from the strips' slices, in the parameter sets of `whole`."""
    parsed = [splice.slices(p.read_bytes()) for p in strips]
    base, base_facts = splice.slices(whole.read_bytes())
    head = [nal for nal, row in base if row is None and hevc.nal_type_of(nal) in (32, 33, 34)]
    head = list(dict.fromkeys(head))
    result = []
    moved = [[splice.readdress(nal, facts, base_facts, top) for nal, row in nals if row is not None]
             for (nals, facts), (top, _) in zip(parsed, rows)]
    if len({len(m) for m in moved}) != 1:
        raise ValueError("the strips have different numbers of pictures")
    for picture in zip(*moved):
        if hevc.is_irap(hevc.nal_type_of(picture[0])):
            result += head
        result += picture
    path.write_bytes(b"".join(b"\0\0\0\1" + n for n in result))


def decoded(path, width, height, ffmpeg):
    """Each decoded frame's bytes: Y, U, V."""
    size = width * height * 3 // 2
    proc = pipe([ffmpeg, "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"], stdout=subprocess.PIPE)
    while data := proc.stdout.read(size):
        yield np.frombuffer(data, np.uint8)
    finish(proc, f"decoding {path.name}")


def same_pixels(joined, strips, rows, width, height, ffmpeg):
    """Whether the joined stream decodes to the strips' own pixels, in every frame."""
    frames = 0
    parts = [decoded(p, width, b - t, ffmpeg) for p, (t, b) in zip(strips, rows)]
    for whole, *each in zip(decoded(joined, width, height, ffmpeg), *parts, strict=True):
        frames += 1
        for data, (t, b) in zip(each, rows):
            n, m = width * height, width * (b - t)
            u, v = n, n + n // 4
            for got, want in ((whole[width * t:width * b], data[:m]), (whole[u + width * t // 4:u + width * b // 4], data[m:m + m // 4]),
                              (whole[v + width * t // 4:v + width * b // 4], data[m + m // 4:])):
                if not np.array_equal(got, want):
                    return dict(exact=False, frame=frames - 1, strip=[t, b])
    return dict(exact=True, frames=frames)


def seams(path, source, width, height, rows, ffmpeg):
    """How far the coding error jumps from one row to the next, at the strips' borders and at other block edges.

    A border shows if the error on its two sides differs more than it does across an ordinary edge of blocks."""
    square, count = np.zeros(height - 1), 0
    for got, want in zip(decoded(path, width, height, ffmpeg), decoded(source, width, height, ffmpeg), strict=True):
        n = width * height
        e = got[:n].reshape(height, width).astype(np.int16) - want[:n].reshape(height, width)
        # Averaged along 16 pixels: a seam is a long edge, and noise is not.
        e = e.reshape(height, -1, 16).mean(axis=2)
        square += ((e[1:] - e[:-1]) ** 2).mean(axis=1)
        count += 1
    jump = np.sqrt(square / count)
    borders = [t - 1 for t, _ in rows[1:]]
    others = [r - 1 for r in range(BLOCK, height, BLOCK) if r - 1 not in borders]
    return dict(at_borders=[round(float(jump[r]), 3) for r in borders], at_other_block_edges=round(float(np.median(jump[others])), 3),
                highest_other=round(float(jump[others].max()), 3))


def picture(paths, frame, row, width, height, ffmpeg, out):
    """The same place in several videos, above each other, enlarged three times: 480x64 around a border."""
    x = (width - 480) // 2
    inputs = sum((["-i", str(p)] for p in paths), [])
    each = "".join(f"[{i}:v]trim=start_frame={frame}:end_frame={frame + 1},setpts=0,setparams=range=tv:colorspace=bt709:color_primaries=bt709:color_trc=bt709,crop=480:64:{x}:{row - 32},scale=iw*3:ih*3:flags=neighbor[p{i}];"
                   for i in range(len(paths)))
    subprocess.run([ffmpeg, "-v", "error", "-y", *inputs, "-filter_complex",
                    each + "".join(f"[p{i}]" for i in range(len(paths))) + f"vstack=inputs={len(paths)}", "-frames:v", "1", str(out)], check=True)


def equal_quality(whole, quality):
    """The whole picture's bytes at a luma PSNR, from its three encodings: straight lines through log(bytes)."""
    points = sorted((r["psnr"][0], math.log(r["bytes"])) for r in whole)
    if not all(math.isfinite(p) for p, _ in points) or not math.isfinite(quality):
        return None
    low = 0 if quality < points[1][0] else 1
    (p, a), (q, b) = points[low:low + 2]
    return math.exp(a + (b - a) * (quality - p) / (q - p)) if q > p else None


def study(name, source, masks, fps, width, height, out, ffmpeg, codec):
    """Every arm of one video."""
    folder = out / name
    folder.mkdir()
    n, suffix = len(masks), "h265" if codec == "nvenc" else "nut"
    if codec == "nvenc":
        splice.wrapper(folder)
    all_rows = (0, height)
    jobs = {f"whole-{qp}": (all_rows, qp, False, 1) for qp in QPS}
    # Closer key frames, for edits: a replaced stretch is rounded out to them.
    closer = {f"{arm}-keys-{part}": (*jobs_for, 2 * fps // part) for part in (2, 4)
              for arm, jobs_for in (("whole-20", (all_rows, 20, False, 1)), ("slices-4", (all_rows, 20, True, 4)))}
    jobs.update(closer)
    jobs.update({f"slices-{k}": (all_rows, 20, True, k) for k in CUTS[1:]})
    for k in CUTS:
        jobs.update({f"strips-{k}-{i}": (rows, 20, True, 1) for i, rows in enumerate(cut(height, k))})
    jobs.update({f"plain-4-{i}": (rows, 20, False, 1) for i, rows in enumerate(cut(height, 4))})

    def run(item):
        arm, (rows, qp, constrained, slices, *gop) = item
        path = folder / f"{arm}.{suffix}"
        encode(source, *(gop or [2 * fps]), rows, qp, constrained, slices, path, ffmpeg, codec)
        mse, by_frame = error(path, source, rows, width, height, ffmpeg)
        sizes, rest = picture_bytes(path, slices) if codec == "nvenc" else (np.full(n, path.stat().st_size / n), 0)
        if len(sizes) != n or len(by_frame) != n:
            raise ValueError(f"{name} {arm}: {len(sizes)} pictures and {len(by_frame)} decoded, not {n}")
        return arm, dict(path=path, rows=rows, gop=gop[0] if gop else 2 * fps, mse=mse, by_frame=by_frame, sizes=sizes, rest=rest)

    with ThreadPoolExecutor(4) as pool:
        got = dict(pool.map(run, jobs.items()))

    held = ~masks.any(axis=1)

    def total(parts):
        share = np.array([r["rows"][1] - r["rows"][0] for r in parts]) / height
        mse = sum(r["mse"] * s for r, s in zip(parts, share))
        sizes = sum(r["sizes"] for r in parts)
        return dict(bytes=int(sizes.sum()) + parts[0]["rest"], psnr=[round(psnr(m), 3) for m in mse],
                    bytes_in_held_frames=int(sizes[held].sum()), bytes_in_key_frames=int(sizes[::parts[0]["gop"]].sum()))

    report = dict(frames=n, held=int(held.sum()), fps=fps, size=[width, height],
                  whole={qp: total([got[f"whole-{qp}"]]) for qp in QPS}, arms={}, changed={})
    arms = {f"slices-{k}": [got[f"slices-{k}"]] for k in CUTS[1:]}
    arms.update({f"strips-{k}": [got[f"strips-{k}-{i}"] for i in range(k)] for k in CUTS})
    arms["plain-4"] = [got[f"plain-4-{i}"] for i in range(4)]
    arms.update({arm: [got[arm]] for arm in closer})
    for arm, parts in arms.items():
        r = total(parts)
        need = equal_quality(report["whole"].values(), r["psnr"][0])
        r.update(against_same_qp=r["bytes"] / report["whole"][20]["bytes"], against_equal_quality=r["bytes"] / need if need else None)
        report["arms"][arm] = r

    for k in CUTS:
        rows = cut(height, k)
        moves = np.array([masks[:, t // BLOCK:-(-b // BLOCK)].any(axis=1) for t, b in rows]).T
        moves[0] = True
        keyed = moves.copy()
        keyed[::2 * fps] = True
        share = np.array([b - t for t, b in rows]) / height
        parts = arms[f"strips-{k}"]
        sizes = np.array([p["sizes"] for p in parts]).T
        report["changed"][k] = dict(
            strips_per_frame=float(moves.sum() / n), area_per_frame=float((moves * share).sum() / n),
            area_per_frame_with_key_frames=float((keyed * share).sum() / n),
            # Bytes of the strips that must be coded, and 12 for each "same as before" slice. Not a real file yet.
            estimated_bytes=int((sizes * keyed).sum() + 12 * (~keyed).sum() + parts[0]["rest"]))
        if codec == "nvenc":
            joined, files = folder / f"joined-{k}.h265", [p["path"] for p in parts]
            try:
                join(files, folder / "slices-4.h265", rows, joined)
                report["changed"][k]["joined"] = same_pixels(joined, files, rows, width, height, ffmpeg)
                if n <= 400:  # slow to compute: the pan and the illustration
                    report["changed"][k]["seams"] = dict(strips=seams(joined, source, width, height, rows, ffmpeg),
                                                         whole=seams(folder / "whole-20.h265", source, width, height, rows, ffmpeg))
            except (ValueError, RuntimeError, hevc.Unsupported) as problem:
                report["changed"][k]["joined"] = dict(exact=None, error=repr(problem)[:400])
    if codec == "nvenc" and (folder / "joined-4.h265").exists():
        border = cut(height, 4)[2][0]
        for frame in (n // 3, 2 * n // 3):
            picture([source, folder / "whole-20.h265", folder / "joined-4.h265"], frame, border, width, height, ffmpeg, folder / f"border-{frame}.png")
    np.savez_compressed(folder / "frames.npz", masks=masks, whole=got["whole-20"]["sizes"], whole_error=got["whole-20"]["by_frame"],
                        **{f"strips_{k}": np.array([p["sizes"] for p in arms[f"strips-{k}"]]) for k in CUTS})
    for r in got.values():
        r["path"].unlink()
    return report


def panned(big, width, height):
    """A slow diagonal pan over one 4K frame: one row down each frame, one column every second."""
    for i in range(PAN):
        yield big[i:i + height, i // 2:i // 2 + width].tobytes()


def synthetic(width, height, count):
    rng = np.random.default_rng(1)
    big = np.kron(rng.integers(0, 256, (height // 8 + 40, width // 8 + 40, 4), np.uint8), np.ones((8, 8, 1), np.uint8))
    for i in range(count):
        frame = big[:height, :width].copy()
        frame[64:160] = big[64 + i // 3:160 + i // 3, :width]  # moves every third frame
        yield frame.tobytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--codec", default="nvenc")
    parser.add_argument("--synthetic", action="store_true")
    parser.add_argument("--uhd", action="store_true", help="4K, without the pan")
    parser.add_argument("--shots", nargs="+", default=["illustration", "recap_native", "linearity_native", "projectile_native"])
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir()
    width, height, report = 1920, 1080, {}
    if args.uhd:
        width, height = 3840, 2160

    def one(name, frames, fps):
        source = out / f"{name}.mkv"
        masks = keep(frames, width, height, fps, source, args.ffmpeg)
        report[name] = study(name, source, masks, fps, width, height, out, args.ffmpeg, args.codec)
        source.unlink()
        (out / "size.json").write_text(json.dumps(report, indent=2) + "\n")
        print(name, json.dumps(report[name]), flush=True)

    if args.synthetic:
        one("synthetic", synthetic(width, height, 130), 30)
        return
    sys.path.insert(0, str(ROOT / "cpp/render/source/tests"))
    import video
    shots = video.build_packages(sorted({*args.shots, "illustration"}), out)
    still = 100
    if not args.uhd:
        big = next(iter([list(rendered(shots["illustration"], 17, 3840, 2160, out, still))[0]]))
        one("pan", panned(np.frombuffer(big, np.uint8).reshape(2160, 3840, 4), width, height), 30)
    for name in args.shots:
        shot = shots[name]
        one(name, rendered(shot, len(shot["keys"]), width, height, out), shot["fps"])


if __name__ == "__main__":
    main()
