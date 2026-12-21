"""Audit full chapter files and actual revisions. Compressed payloads, not render costs."""
import argparse
from fractions import Fraction
import gzip
import hashlib
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).parent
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
