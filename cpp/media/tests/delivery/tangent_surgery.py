"""Private Linux one-core trial. Run under the guest's 600s guard, short private TMPDIR.

ninja -C build/release pq-tangent-frames palladiond
tools/env python3 -Bu cpp/media/tests/delivery/tangent_surgery.py
With tangent_sparse.h and target pq-tangent-borrow add --borrow; only
the repair changes. Keep the dense CLI donor and full fresh reference.
Alternatively --bank uses an independent packet per distinct missing
key in the repair. Compare pixels and clock, measure packet differences.
Warm release libraries, pinned FFmpeg and sibling tangent_plan.py + n1_canvas.py.
No GPU, cache, publication, audio, persistent packages, movies or raw dumps.
"""
import argparse
from fractions import Fraction
from hashlib import sha256
import os
from pathlib import Path
import subprocess as sp
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import tangent_plan as plan
from tangent_plan import LO, HI, file_hash, need
from n1_canvas import check_extent

REPO = Path(os.environ["PALLADION_ROOT"]).resolve()
INSTALL = Path(os.environ["PALLADION_INSTALL"]).resolve()
FF = INSTALL / "bin/ffmpeg"
PROBE = INSTALL / "bin/ffprobe"
SIZE = 1920 * 1080 * 4
COUNT = HI - LO
RATE = 30
GOP = 12
TAGS = ["-color_primaries", "bt709", "-color_trc", "iec61966-2-1"]


def encode(exe, root, pair, phase, lo, hi, dst):
    entry = pair[phase]
    pkg = root/phase/"scene.pldn"
    need(file_hash(pkg) == entry["package_sha256"], "changed package")
    pixels = []
    # The two child processes share the caller's single CPU affinity.
    # Validate each frame key before submitting, including every hold.
    args = [FF, "-nostdin", "-n", "-v", "error", "-xerror", "-filter_threads", "1",
            "-threads", "1", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", "1920x1080",
            "-framerate", str(RATE), *TAGS, "-i", "pipe:0", "-map", "0:v:0",
            "-fps_mode", "passthrough", "-c:v", "ffv1", "-threads", "1", "-level", "3",
            "-pix_fmt", "bgra", *TAGS, "-f", "matroska", dst]
    with sp.Popen([exe, pkg, entry["package_hash"], str(lo), str(hi)], stdout=sp.PIPE) as producer:
        with sp.Popen(args, stdin=sp.PIPE) as writer:
            for i in range(lo, hi):
                key = producer.stdout.read(64)
                need(key == entry["frames"][i-LO][1].encode(), ("short or wrong frame key", phase, i))
                frame = producer.stdout.read(SIZE)
                need(len(frame) == SIZE, ("short RGBA", phase, i))
                pixels.append(sha256(frame).digest())
                need(writer.stdin.write(frame) == SIZE, "short pipe")
            need(not producer.stdout.read(1) and producer.wait() == 0, "producer failed or overran")
            writer.stdin.close()
            need(writer.wait() == 0, "encoder failed")
    print(dst.name, "source", phase, "submitted", len(pixels), "pipe_B", SIZE*len(pixels))
    return pixels


def probe(path, count, independent=()):
    check_extent(path)
    p = sp.run([PROBE, "-v", "error", "-threads", "1", "-show_packets", "-show_streams",
                "-show_format", "-show_data_hash", "sha256", "-of", "json", path],
               capture_output=True, check=True, timeout=30)
    need(not p.stderr, p.stderr[:400])
    info = plan.load(p.stdout)
    s, = info["streams"]
    for key, value in dict(codec_type="video", codec_name="ffv1", width=1920, height=1080,
                           pix_fmt="bgra", field_order="progressive", color_range="pc",
                           color_transfer="iec61966-2-1", color_primaries="bt709",
                           time_base="1/1000", avg_frame_rate="30/1").items():
        need(s.get(key) == value, (path.name, key, s.get(key), value))
    need(s.get("color_space") in ("gbr", "rgb") and s["extradata_size"] and s["extradata_hash"],
         (path.name, "matrix/config", s))
    config = tuple(s.get(k) for k in ("color_space", "extradata_size", "extradata_hash",
                                      "chroma_location", "sample_aspect_ratio", "display_aspect_ratio"))
    need(Fraction(info["format"]["duration"]) == Fraction(count, RATE), (path.name, "end"))
    rows = info["packets"]
    need(len(rows) == count, (path.name, "count", len(rows), count))
    packets = []
    for i, row in enumerate(rows):
        need(row["stream_index"] == 0 and row["pts"] == row["dts"] == (1000*i+15)//RATE
             and row["duration"] in (33, 34) and int(row["size"]) > 0 and row["data_hash"]
             and row["flags"].strip("_") in ("", "K") and not row.get("side_data_list"),
             (path.name, i, row))
        packets.append((row["data_hash"], int(row["size"]), row["flags"], row["duration"]))
    resets = [i for i, row in enumerate(packets) if "K" in row[2]]
    expected = sorted(set(range(0, count, GOP)).union(independent))
    need(resets == expected, (path.name, "reset schedule", resets))
    print(path.name, "packets", count, "payload_B", payload(packets), "closed_B", path.stat().st_size)
    return config, packets, resets


def payload(rows):
    return sum(p[1] for p in rows)


def copy(inputs, outputs):
    sp.run([FF, "-nostdin", "-n", "-v", "error", "-xerror", "-threads", "1", *inputs,
            "-map", "0:v:0", "-c:v", "copy", "-bsf:v", "setts=duration=33", *outputs],
           check=True, timeout=30)


def assemble(root, a, b):
    need(not (root/"fresh.mkv").exists(), "premature reference")
    copy(["-i", root/"donor.mkv"],
         ["-f", "segment", "-segment_frames", f"{a},{b}", "-reset_timestamps", "1",
          root/"part-%03d.mkv"])
    manifest = root/"cuts.txt"
    with manifest.open("x") as out:
        for name, count in [("part-000", a), ("repair", b-a)]:
            ms, rem = divmod(count*1000, RATE)
            need(not rem, "cut off millisecond grid")
            out.write(f"file {name}.mkv\nduration {ms//1000}.{ms%1000:03d}\n")
        out.write("file part-002.mkv\n")
    copy(["-f", "concat", "-safe", "1", "-i", manifest],
         ["-f", "matroska", root/"joined.mkv"])


def decode(path, n):
    # Separate process per file, one tight picture at a time.
    frames, full = [], sha256()
    with sp.Popen([FF, "-nostdin", "-xerror", "-v", "error", "-threads", "1",
                   "-filter_threads", "1", "-err_detect", "explode+crccheck", "-i", path,
                   "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "rgba",
                   "-threads", "1", "-f", "rawvideo", "pipe:1"], stdout=sp.PIPE) as p:
        for i in range(n):
            frame = p.stdout.read(SIZE)
            need(len(frame) == SIZE, (path.name, "short decode", i))
            full.update(frame)
            frames.append(sha256(frame).digest())
        need(not p.stdout.read(1) and p.wait() == 0, (path.name, "decode/overrun"))
    print(path.name, "decoded", n, "rgba_sha256", full.hexdigest())
    return frames


def changes(old, new):
    return [i for i, (x, y) in enumerate(zip(old, new, strict=True), LO) if x != y]


def borrow(binary, root, pair, lo, hi, arm):
    entry = pair["after"]
    pkg = root/"after/scene.pldn"
    need(file_hash(pkg) == entry["package_sha256"], "changed repair input")
    keys = "".join(key+"\n" for _, key in entry["frames"][lo-LO:hi-LO])
    sp.run([binary, pkg, entry["package_hash"], str(lo), str(hi), root/(arm+".mkv"), arm],
           input=keys.encode("ascii"), check=True, timeout=120)


def encode_bank(binary, root, pair, a, b, before, after, resets):
    entry = pair["after"]
    pkg = root/"after/scene.pldn"
    need(file_hash(pkg) == entry["package_sha256"], "changed bank input")
    wanted = set(after[a:b])
    chosen = {}
    for i in resets:
        if before[i] in wanted:
            chosen.setdefault(before[i], i)
    selection = ["-"] * COUNT
    for key, i in chosen.items():
        selection[i] = key
    submitted = len(wanted)-len(chosen)
    need(0 < submitted < b-a and len(wanted) <= 32, "no bank opportunity or over budget")
    request = "".join(key+"\n" for key in selection + after[a:b])
    reply = sp.check_output([binary, pkg, entry["package_hash"], str(LO+a), str(LO+b),
                             root/"repair.mkv", "bank", root/"donor.mkv"],
                            input=request.encode("ascii"), timeout=120)
    need(reply == f"bank_submitted={submitted}\n".encode(), ("wrong actual submissions", reply))
    print("BANK dirty", b-a, "donor reset keys", len(chosen), "actual submissions", submitted,
          "saved_codec_in_B", SIZE*(b-a-submitted))
    return chosen


def check_bank(keys, chosen, original, body):
    # Every replay (including the first use of a donor reset) must
    # preserve the actual packet. Equal-key counts alone aren't enough.
    known = {k: original[i][:3] for k, i in chosen.items()}
    for key, row in zip(keys, body, strict=True):
        if known.setdefault(key, row[:3]) != row[:3]:
            return False
    return True


def run(exe, root, pair, borrowed=None, bank=False):
    print("PAIR_SHA256", plan.digest(plan.pack(pair)))
    before, after = plan.cpu_keys(pair)
    print("key_changes", changes(before, after), "new_distinct", len(set(after)-set(before)))
    donor = root/"donor.mkv"
    original = encode(exe, root, pair, "before", LO, HI, donor)
    profile, old, resets = probe(donor, COUNT)
    # Only the donor's observed boundaries and a prospective schedule
    # for the same encoder. The actual fresh resets can falsify it later.
    starts = dict(before=[LO+i for i in resets], after=list(range(LO, HI, GOP)))
    units = plan.challenge(before, after, starts, "DONOR starts + projected edit")
    dirty = [(a, b) for a, b, op in units if op == "repair"]
    lo, hi = dirty[0][0], dirty[-1][1]
    need(LO < lo < hi < HI and sum(b-a for a, b in dirty) == hi-lo, "need one interior span")
    a, b = lo-LO, hi-LO
    if bank:
        chosen = encode_bank(borrowed, root, pair, a, b, before, after, resets)
        repair = None
    elif borrowed:
        need(hi-lo == 60, "expected one 60-position repair")
        borrow(borrowed, root, pair, lo, hi, "repair")
        repair = None  # collect only from the sealed movie below
    else:
        repair = encode(exe, root, pair, "after", lo, hi, root/"repair.mkv")
    assemble(root, a, b)
    counts = {"donor": COUNT, "repair": b-a, "part-000": a, "part-001": b-a,
              "part-002": COUNT-b, "joined": COUNT}
    sealed = {name: file_hash(root/(name+".mkv")) for name in counts}
    print("CLOSED before fresh", sealed["joined"], flush=True)

    # No more candidate writes. New evaluator, rasterizer and full encode
    # of the other package, not a reorder of the donor's decoded images.
    fresh = encode(exe, root, pair, "after", LO, HI, root/"fresh.mkv")
    need(all(file_hash(root/(name+".mkv")) == h for name, h in sealed.items()), "changed after close")
    counts["fresh"] = COUNT
    packets = {"donor": old}
    for name, n in counts.items():
        if name == "donor":
            continue
        extra = {"repair": range(b-a), "joined": range(a,b)}.get(name, ()) if bank else ()
        cfg, packets[name], _ = probe(root/(name+".mkv"), n, extra)
        need(cfg == profile, (name, "incompatible stream"))
    head, stale, tail = (packets[f"part-{j:03d}"] for j in range(3))
    need(head + stale + tail == old, "split changed packets")
    need(head + packets["repair"] + tail == packets["joined"], "join changed packets")
    if bank:
        keys, body = after[a:b], packets["repair"]
        need(check_bank(keys, chosen, old, body), "wrong key replay")
        seen = set(chosen)
        hits = []
        for i, key in enumerate(keys):
            if key in seen:
                hits.append(i)
            seen.add(key)
        swap = next(((x,y) for x in hits for y in hits if x < y and body[x][0] != body[y][0]), None)
        need(swap, "no distinct replays for the order negative")
        x, y = swap
        wrong = body.copy()
        wrong[x], wrong[y] = wrong[y], wrong[x]
        need(not check_bank(keys, chosen, old, wrong), "accepted same-multiset replay swap")
        print("REFUSED replay swap at", lo+x, lo+y)
        ref = packets["fresh"]
        need(head == ref[:a] and tail == ref[b:], "packet change outside bank")
        print("BANK vs fresh G12 changed_packets", len(changes(packets["joined"], ref)),
              "repair_payload_delta_B", payload(body)-payload(ref[a:b]),
              "full_file_delta_B", (root/"joined.mkv").stat().st_size-(root/"fresh.mkv").stat().st_size)
    else:
        need(packets["joined"] == packets["fresh"], "fresh packet mismatch")

    expected = dict(donor=original, repair=fresh[a:b], fresh=fresh, joined=fresh)
    expected.update({"part-000": original[:a], "part-001": original[a:b], "part-002": original[b:]})
    for name, n in counts.items():
        actual = decode(root/(name+".mkv"), n)
        need(actual == expected[name], (name, "wrong decoded order"))
        if name == "repair":
            if repair is not None:
                need(actual == repair, "CLI lost submitted repair pixels")
            repair = actual
    need(original[:a] + repair + original[b:] == fresh, "wrong blind repair")
    pixels = changes(original, fresh)
    compressed = changes(old, packets["fresh"])
    need(pixels and compressed and set(pixels) <= set(changes(before, after)), "key/pixel discrepancy")
    need(stale[:GOP] != packets["repair"][:GOP] and original[a:a+GOP] != repair[:GOP],
         "first dirty unit lacks a pixel or packet witness")
    print("REFUSED untreated pixels", pixels, "packets", compressed, "and first dirty unit", dirty[0])
    print("REMUX split", COUNT, "discard", len(stale), "join", COUNT, "kept", len(head)+len(tail),
          "kept_B", payload(head)+payload(tail), "repair_B", payload(packets["repair"]))
    print("VERIFY probed", sum(counts.values()), "decoded", sum(counts.values()),
          "RGBA_B", SIZE*sum(counts.values()))
    print("PASS two packages; CPU Hybrid64 one step; isolated stretches, clock, ordered FFV1 and pixels")
    if borrowed and not bank:
        # Separate from the measured candidate. Retain the backing of an
        # actual submitted picture through later mutations; poison reset
        # pixels and test row padding. A fresh G12 begins at this same cut.
        borrow(borrowed, root, pair, lo, lo+GOP, "control")
        path = root/"control.mkv"
        cfg, body, _ = probe(path, GOP)
        need(cfg == profile and body == packets["fresh"][a:a+GOP], "control profile or packets")
        need(decode(path, GOP) == fresh[a:a+GOP], "control pixels")
        print("PASS additional padded/COW/reset control; submissions, probes, decodes", GOP,
              "extra decoded RGBA_B", GOP*SIZE)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=REPO/"build/release")
    arms = parser.add_mutually_exclusive_group()
    arms.add_argument("--borrow", action="store_true")
    arms.add_argument("--bank", action="store_true")
    args = parser.parse_args()
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1, "one pinned Linux CPU required")
    tmp = Path(os.environ["TMPDIR"])
    need(tmp.is_absolute() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
    binary = args.build_dir.resolve()/"bin/pq-tangent-frames"
    need(binary.is_file(), "build pq-tangent-frames first")
    borrowed = binary.with_name("pq-tangent-borrow") if args.borrow or args.bank else None
    need(not borrowed or borrowed.is_file(), "build pq-tangent-borrow with the painter header first")
    plan.capture(args.build_dir, lambda root, pair: run(binary, root, pair, borrowed, args.bank))
