"""Audit full chapter files and actual revisions. Compressed payloads, not render costs."""
import argparse
from fractions import Fraction
import gzip
import hashlib
import json
from pathlib import Path
import re
from statistics import mean, median
import subprocess

ROOT = Path(__file__).parent
ARCHIVE = "d148a640437bb6b61d015e2409fceb570adccba523ab71264554092a37c64a11"
CHAPTER = re.compile(r"(calcab|calcbc|ranal|linalg|ap1|ap2|apchem)-u[0-9]+c[0-9]+-[a-z0-9-]+")
ORIGINAL, REPAIR = "final.mp4", "repair/final.mp4"


def select(ledger):
    if ledger[-1]["stage"] != "publish_platform" or ledger[-1]["state"] != "platform_public":
        return None
    judge = next(row for row in reversed(ledger) if row["stage"] == "judge")
    if judge["artifact"] not in (ORIGINAL, REPAIR) or judge["state"] not in ("passed", "escalated"):
        raise ValueError("unknown local release candidate")
    return judge["artifact"], judge["state"]


def inventory(root):
    seen = set()
    for item in json.loads((root/"index.json").read_bytes()):
        project = item["id"]
        if not CHAPTER.fullmatch(project) or project.startswith(("ap2-u15c01-", "calcab-u8c05-")):
            continue
        if project in seen:
            raise ValueError("duplicate project")
        seen.add(project)
        source = root/project/"source"
        ledger = (source/"ledger.json").read_bytes()
        release = select(json.loads(ledger))
        if bool(item["published"]) != bool(release):
            raise ValueError("index and ledger disagree")
        if release:
            file, state = release
            yield dict(project=project, file=file, decision=state, ledger_sha256=hashlib.sha256(ledger).hexdigest())


def _payload(packet):
    if not re.fullmatch("SHA256:[0-9a-f]{64}", packet["data_hash"]) or "C" in packet["flags"]:
        raise ValueError("corrupt packet or missing digest")
    return bytes.fromhex(packet["data_hash"][7:])


def unpack(streams, packets):
    by_type = {s["codec_type"]: s for s in streams}
    if len(streams) != 2 or set(by_type) != {"audio", "video"}:
        raise ValueError("expected one video and one audio stream")
    v, a = by_type["video"], by_type["audio"]
    if ((v["codec_name"], v["width"], v["height"], v["pix_fmt"], Fraction(v["r_frame_rate"])) !=
            ("h264", 1920, 1080, "yuv420p", 30) or a["codec_name"] != "aac" or a["index"] == v["index"]):
        raise ValueError("unexpected master format")
    for s in streams:
        if not re.fullmatch("SHA256:[0-9a-f]{64}", s["extradata_hash"]):
            raise ValueError("missing decoder configuration")
    vp = [p for p in packets if p["stream_index"] == v["index"]]
    ap = [p for p in packets if p["stream_index"] == a["index"]]
    if not ap or len(ap)+len(vp) != len(packets) or len(vp) != int(v["nb_frames"]) or len(ap) != int(a["nb_frames"]):
        raise ValueError("packet count differs from header")
    audio = dict(channels=a["channels"], rate=int(a["sample_rate"]), config=a["extradata_hash"],
                 bytes=sum(int(p["size"]) for p in ap), packets=len(ap),
                 digest=hashlib.sha256(b"".join(map(_payload, ap))).hexdigest())
    return dict(video=video(vp, Fraction(v["time_base"]), v["extradata_hash"]), audio=audio)


def probe(path):
    with path.open("rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    fields = ("packet=stream_index,pts,size,flags,data_hash:"
              "stream=index,codec_type,codec_name,width,height,pix_fmt,sample_rate,channels,"
              "nb_frames,time_base,r_frame_rate,extradata_hash")
    output = subprocess.run(["ffprobe", "-v", "error", "-f", "mov", "-show_packets", "-show_streams",
                             "-show_entries", fields, "-show_data_hash", "sha256", "-of", "json", path],
                            check=True, capture_output=True)
    if output.stderr:
        raise ValueError("demuxer reported errors")
    data = json.loads(output.stdout)
    return dict(sha256=digest, size=path.stat().st_size, **unpack(data["streams"], data["packets"]))


def collect(root):
    for row in inventory(root):
        source = root/row["project"]/"source"
        result = dict(row, final=probe(source/row["file"]))
        if row["file"] == REPAIR:
            result["before"] = probe(source/ORIGINAL)
        yield result


def video(packets, tick, codec):
    """Split in decode order, check each group spans consecutive presentation positions."""
    pts = sorted(int(p["pts"]) for p in packets)
    if not pts or len(set(pts)) != len(pts) or tick <= 0 or "K" not in packets[0]["flags"]:
        raise ValueError("ambiguous timeline or missing initial keyframe")
    order = {stamp: i for i, stamp in enumerate(pts)}
    starts = [i for i, p in enumerate(packets) if "K" in p["flags"]]
    sizes = [0]*len(pts)
    groups = []
    for start, stop in zip(starts, starts[1:]+[len(pts)], strict=True):
        h = hashlib.sha256()
        size = 0
        for p in packets[start:stop]:
            at = order[int(p["pts"])]
            if not start <= at < stop:
                raise ValueError("reordered across group")
            h.update((at-start).to_bytes(4, "little"))
            h.update(_payload(p))
            sizes[at] = int(p["size"])
            size += sizes[at]
        groups.append([stop-start, size, h.hexdigest()])
    drift = max(abs((t-pts[0])*tick.numerator*30-i*tick.denominator) for i, t in enumerate(pts))
    rolling = peak = sum(sizes[:30])
    for i in range(30, len(pts)):
        rolling += sizes[i]-sizes[i-30]
        peak = max(peak, rolling)
    return dict(config=codec, frames=len(pts), offset_s=float(pts[0]*tick), peak_30=peak if len(pts) >= 30 else None,
                max_grid_error_s=drift/(30*tick.denominator), groups=groups)


def match(a, b):
    """Weighted common subsequence of whole groups; prefer same-position matches on ties.

    Payload and *relative display order* must match. Do not infer decoder
    independence or identical output pictures from keyframe flags.
    """
    left, right = a["groups"], b["groups"]
    n, m = len(left), len(right)
    # Each cell maximizes (matched frames, matched frames at the same position).
    # Keep only one score row and a byte of traceback per cell.
    trace = [bytearray(m+1) for _ in range(n+1)]
    scores = [(0, 0)]*(m+1)
    same = a["config"] == b["config"]
    x = 0
    for i, lhs in enumerate(left, 1):
        y = 0
        diagonal = (0, 0)
        for j, rhs in enumerate(right, 1):
            up = scores[j]
            best = max(up, scores[j-1])
            trace[i][j] = 1 if up == best else 2
            if same and lhs == rhs:
                option = (diagonal[0]+lhs[0], diagonal[1]+(lhs[0] if x == y else 0))
                if option > best:
                    best, trace[i][j] = option, 3
            diagonal, scores[j] = up, best
            y += rhs[0]
        x += lhs[0]
    i, j, x, y = n, m, a["frames"], b["frames"]
    ranges, size = [], 0
    while i and j:
        direction = trace[i][j]
        if direction & 1:
            i -= 1
            x -= left[i][0]
        if direction & 2:
            j -= 1
            y -= right[j][0]
        if direction == 3:
            count, amount, _ = left[i]
            size += amount
            if ranges and ranges[-1][:2] == [x+count, y+count]:
                count += ranges.pop()[2]
            ranges.append([x, y, count])
    return dict(matched=scores[m][0], same_position=scores[m][1], matched_bytes=size, ranges=ranges[::-1])


def _aligned(a, b):
    def groups(video):
        i = 0
        for group in video["groups"]:
            yield i, group
            i += group[0]
    old = dict(groups(a))
    return {i for start, group in groups(b) if a["config"] == b["config"] and old.get(start) == group
            for i in range(start, start+group[0])}


def verify(before, final, original, edit):
    a, b = before["video"], final["video"]
    if len(original) != a["frames"] or len(edit) != b["frames"]:
        raise ValueError("decoded length disagrees with packet positions")
    result = match(a, b)
    errors = sum(original[x+i] != edit[y+i] for x, y, count in result["ranges"] for i in range(count))
    unchanged = {i for i, (l, r) in enumerate(zip(original, edit)) if l == r}
    return dict(matched=result["matched"], differences=errors, same_position=len(unchanged),
                same_position_outside=len(unchanged-_aligned(a, b)))


def decode(path, row):
    with path.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != row["sha256"]:
            raise ValueError("wrong master")
    cmd = ["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "2", "-filter_threads", "1",
           "-hwaccel", "none", "-f", "mov", "-i", path, "-map", "0:v:0", "-fps_mode", "passthrough",
           # Output carries no timestamps. Avoid muxer rounding collisions on
           # uneven source PTS; one raw frame per decoded position, in order.
           "-vf", "settb=1/30,setpts=N", "-pix_fmt", "+yuv420p", "-threads", "1", "-f", "rawvideo", "-"]
    frames = []
    size = 1920*1080*3//2
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        while raw := proc.stdout.read(size):
            if len(raw) != size:
                raise ValueError("partial frame")
            frames.append(hashlib.sha256(raw).digest())
        if proc.wait():
            raise ValueError("decode failed")
    return frames


def ripple(row):
    a, b = row["before"]["video"], row["final"]["video"]
    return a["frames"] != b["frames"] or match(a, b)["matched"] > len(_aligned(a, b))


def checks(rows, *, followup=False):
    by_series = {}
    for row in rows:
        if "before" in row:
            by_series.setdefault(row["project"].split("-")[0], []).append(row)
    first = [min(group, key=lambda r: hashlib.sha256(("c11-master-check-v1/"+r["project"]).encode()).digest())
             for _, group in sorted(by_series.items())]
    if followup:
        taken = {r["project"] for r in first}
        return [r for r in rows if "before" in r and r["project"] not in taken and ripple(r)]
    return first


def payload(video):
    return sum(g[1] for g in video["groups"])


def transfer(training, target):
    def totals(rows):
        items = [r["final"]["video"] for r in rows]
        return sum(map(payload, items)), sum(v["frames"] for v in items)

    size, n = totals(training)
    actual, length = totals(target)
    rate = size/n
    return dict(chapters=len(target), frames=length, bytes=actual,
                signed_total_error=length*rate/actual-1,
                chapter_mape=mean(abs(v["frames"]*rate/payload(v)-1) for v in (r["final"]["video"] for r in target)))


def compact(row):
    """Keep within-chapter group equality, not a digest per keyframe in git."""
    result = {k: v for k, v in row.items() if k not in ("before", "final")}
    labels = {}
    for field in ("before", "final"):
        if field in row:
            v = row[field]["video"]
            raw = json.dumps(v["groups"], separators=(",", ":")).encode()
            groups = [[n, size, labels.setdefault(digest, len(labels))] for n, size, digest in v["groups"]]
            result[field] = dict(row[field], video=dict(v, groups=groups, groups_sha256=hashlib.sha256(raw).hexdigest()))
    return result


def revisions(pairs):
    frames = aligned = matched = size = matched_bytes = same_length = same_length_gain = unchanged_audio = improved = 0
    aligned_fractions, matched_fractions = [], []
    for row in pairs:
        before, final = row["before"], row["final"]
        a, b = before["video"], final["video"]
        fixed = len(_aligned(a, b))
        result = match(a, b)
        gain = result["matched"]-fixed
        if gain < 0:
            raise ValueError("alignment lost a same-position solution")
        frames += b["frames"]
        aligned += fixed
        matched += result["matched"]
        size += payload(b)
        matched_bytes += result["matched_bytes"]
        aligned_fractions.append(fixed/b["frames"])
        matched_fractions.append(result["matched"]/b["frames"])
        improved += gain > 0
        if a["frames"] == b["frames"]:
            same_length += 1
            same_length_gain += gain
        unchanged_audio += before["audio"] == final["audio"]
    return dict(pairs=len(pairs), frames=frames, aligned=aligned, matched=matched,
                median_aligned=median(aligned_fractions), median_matched=median(matched_fractions),
                bytes=size, matched_bytes=matched_bytes, improved=improved, same_length=same_length,
                same_length_gain=same_length_gain, unchanged_audio=unchanged_audio)


def report(rows):
    raw = (ROOT/"population.jsonl").read_bytes()
    if hashlib.sha256(raw).hexdigest() != "f78a8aaacca1f431c241788b15cb661614fd73c10eb597fa01f43ea99146f277":
        raise ValueError("different calibration population")
    earlier = {c["project"] for c in map(json.loads, raw.splitlines())}
    training = [r for r in rows if r["project"] in earlier]
    test = {}
    for row in rows:
        if row["project"] not in earlier:
            series = row["project"].split("-")[0]
            test.setdefault(series, []).append(row)
    finals = [r["final"] for r in rows]
    videos = [f["video"] for f in finals]
    bursts = [v["peak_30"]*v["frames"]/(30*payload(v)) for v in videos]
    return dict(chapters=len(rows), escalated=sum(r["decision"] == "escalated" for r in rows),
                frames=sum(v["frames"] for v in videos), total_bytes=sum(f["size"] for f in finals),
                video_bytes=sum(map(payload, videos)), audio_bytes=sum(f["audio"]["bytes"] for f in finals),
                median_burst=median(bursts), peak_burst=max(bursts),
                max_grid_error_s=max(v["max_grid_error_s"] for v in videos),
                training_chapters=len(training), training_frames=sum(r["final"]["video"]["frames"] for r in training),
                training_bytes=sum(payload(r["final"]["video"]) for r in training),
                transfer={k: transfer(training, v) for k, v in sorted(test.items())},
                combined=transfer(training, [r for r in rows if r["project"] not in earlier]),
                other_math=transfer(training, test["calcab"]+test["linalg"]),
                passed_ap1=transfer(training, [r for r in test["ap1"] if r["decision"] == "passed"]),
                changed_groups=revisions([r for r in rows if "before" in r and
                                          r["before"]["video"]["groups_sha256"] != r["final"]["video"]["groups_sha256"]]),
                passed_revisions=revisions([r for r in rows if "before" in r and r["decision"] == "passed"]),
                revisions=revisions([r for r in rows if "before" in r]))


def load():
    raw = gzip.decompress((ROOT/"masters.jsonl.gz").read_bytes())
    if hashlib.sha256(raw).hexdigest() != ARCHIVE:
        raise ValueError("different master archive")
    return list(map(json.loads, raw.splitlines()))


def decoded_checks(root, *, followup=False):
    result = {}
    for row in checks(load(), followup=followup):
        source = root/row["project"]/"source"
        result[row["project"]] = verify(row["before"], row["final"],
                                        decode(source/ORIGINAL, row["before"]),
                                        decode(source/REPAIR, row["final"]))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--collect", type=Path, metavar="REFERENCE_ROOT")
    action.add_argument("--decode", type=Path, metavar="REFERENCE_ROOT")
    action.add_argument("--followup", type=Path, metavar="REFERENCE_ROOT")
    args = parser.parse_args()
    if args.collect:
        for row in collect(args.collect):
            print(json.dumps(compact(row), separators=(",", ":")), flush=True)
    elif args.decode or args.followup:
        print(json.dumps(decoded_checks(args.decode or args.followup, followup=bool(args.followup)), indent=2))
    else:
        print(json.dumps(report(load()), indent=2))
