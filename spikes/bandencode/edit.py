"""Can one strip of one stretch of time be replaced inside a finished HEVC file, without encoding anything else?

A video is encoded with a key frame every 30 frames. An "edit" then changes what one strip shows in frames 37 to 52.
Only that strip is encoded again, only from the key frame before the edit to the next one, in a session of its own.
Its slices replace the old ones. The file must then decode to the new strip there and to the old pixels everywhere
else, in space and in time.

    python3 edit.py nvenc OUT       # on an NVIDIA machine
    python3 edit.py x265 OUT        # no GPU: strips are flat and still at their edges, which x265 needs

That x265 case checks this program. Whether it holds for any content is NVENC's question: there the strip gets another
texture, moving across its edges.

`short` stops the new strip where the edit ends, short of the next key frame. The old pictures after it then predict
from pixels that are gone, so it must fail. So must `plain`, NVENC without its constrained mode.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

import numpy as np

import hevc
import splice
from splice import BAND, H, N, SLICES, W

GOP, EDIT = 30, (37, 53)
TOP, BOTTOM = BAND * H // SLICES, (BAND + 1) * H // SLICES
# `slices`: the finished file came from one session. `strips`: from one session per strip.
TRIALS = dict(nvenc={"slices": True, "strips": True, "short": False, "plain": False}, x265={"slices": True, "strips": True, "short": False})


def video(edited, still):
    old, new = splice.frames("x", still), splice.frames("other", False)
    for i, (planes, others) in enumerate(zip(old, new)):
        if edited and EDIT[0] <= i < EDIT[1]:
            planes = [p.copy() for p in planes]
            for p, q, scale in zip(planes, others, (1, 2, 2)):
                strip = slice(TOP // scale, BOTTOM // scale)
                # Only recoloured for x265: at new content or vertical motion it looks past even a flat edge.
                p[strip] = p[strip] // 2 + 64 if still else q[strip]
        yield planes


def rows(source, top, bottom, first=0, last=N):
    for i, planes in enumerate(source):
        if first <= i < last:
            yield [p[top // k:bottom // k] for p, k in zip(planes, (1, 2, 2))]


def strips():
    return [(i * H // SLICES, (i + 1) * H // SLICES) for i in range(SLICES)]


def finished(encoder, setting, out, ffmpeg):
    """The file before the edit: its NAL units with each slice's first row, and its parameter sets."""
    still, constrained = encoder == "x265", setting != "plain"
    path = out / f"{encoder}-{setting}-before.h265"
    splice.write(video(False, still), encoder, constrained, H, SLICES, GOP, path, ffmpeg)
    if setting == "strips":
        import size
        parts = []
        for top, bottom in strips():
            parts.append(out / f"{encoder}-{setting}-{top}.h265")
            splice.write(rows(video(False, still), top, bottom), encoder, constrained, bottom - top, 1, GOP, parts[-1], ffmpeg)
        size.join(parts, path, strips(), path)
        for p in parts:
            p.unlink()
    return path


def trial(encoder, setting, out, ffmpeg):
    still, constrained = encoder == "x265", setting != "plain"
    before = finished(encoder, setting, out, ffmpeg)
    first = EDIT[0] // GOP * GOP
    last = EDIT[1] if setting == "short" else -(-EDIT[1] // GOP) * GOP
    part, after = out / f"{encoder}-{setting}-strip.h265", out / f"{encoder}-{setting}-after.h265"
    splice.write(rows(video(True, still), TOP, BOTTOM, first, last), encoder, constrained, BOTTOM - TOP, 1, GOP, part, ffmpeg)

    nals, facts = splice.slices(before.read_bytes())
    new, own = splice.slices(part.read_bytes())
    new = [splice.readdress(nal, own, facts, TOP) for nal, row in new if row is not None]
    places = [i for i, (_, row) in enumerate(nals) if row == TOP]
    if len(places) != N or len(new) != last - first:
        raise ValueError(f"{len(places)} old strips and {len(new)} new ones")
    result = [nal for nal, _ in nals]
    for i, nal in zip(places[first:last], new):
        if hevc.nal_type_of(result[i]) != hevc.nal_type_of(nal):
            raise ValueError("a key frame would share a picture with an ordinary one")
        result[i] = nal
    after.write_bytes(b"".join(b"\0\0\0\1" + n for n in result))

    want = splice.decode(before, ffmpeg).copy()
    got, strip = splice.decode(after, ffmpeg), splice.decode(part, ffmpeg, BOTTOM - TOP)
    for whole, piece in zip(splice.rows_of(want[first:last], TOP, BOTTOM), splice.rows_of(strip, 0, BOTTOM - TOP)):
        whole[...] = piece  # views into `want`
    wrong = (got != want).reshape(N, -1).any(axis=1)
    seen = np.abs(splice.rows_of(got, TOP, BOTTOM)[0][EDIT[0]].astype(int) - splice.rows_of(splice.decode(before, ffmpeg), TOP, BOTTOM)[0][EDIT[0]]).mean()
    return dict(encoder=encoder, setting=setting, exact=not wrong.any(), wrong_frames=np.flatnonzero(wrong)[[0, -1]].tolist() if wrong.any() else None,
                replaced=dict(frames=[first, last], rows=[TOP, BOTTOM]), edit_changed_luma_by=round(float(seen), 1),
                pixels_encoded_again=(last - first) * (BOTTOM - TOP) / (N * H), bytes=dict(before=before.stat().st_size, new_strip=part.stat().st_size,
                                                                                         after=after.stat().st_size))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("encoder", choices=("nvenc", "x265"))
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    args.output.mkdir()
    results, wrong = {}, []
    for setting, needed in TRIALS[args.encoder].items():
        try:
            results[setting] = trial(args.encoder, setting, args.output, args.ffmpeg)
        except (ValueError, RuntimeError, subprocess.CalledProcessError, hevc.Unsupported) as error:
            results[setting] = dict(encoder=args.encoder, setting=setting, exact=None, error=repr(error)[:600])
        print(json.dumps(results[setting]), flush=True)
        (args.output / "edit.json").write_text(json.dumps(results, indent=2) + "\n")
        if results[setting]["exact"] is not needed:
            wrong.append(setting)
    if wrong:
        sys.exit(f"not as expected: {wrong}")
    print("all as expected")


if __name__ == "__main__":
    main()
