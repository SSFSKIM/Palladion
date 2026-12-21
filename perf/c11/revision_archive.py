"""Extract paired file evidence after strict collection. No rendering or new attestation."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path

from . import evidence, picture_identity, quality, revision, screen

require = evidence.require
PHASES = ("first", "edit")


def frames(folder, record):
    """Authenticate each K4 window. Keep the incoming delta of a shared picture."""
    out = []
    for window in record["windows"]:
        start, end = window["start"], window["end"]
        require(type(start) is int and start == max(0, len(out)-1)
                and type(end) is int and end > len(out), "gap or stale overlap")
        raw = (folder/f"{start}.json").read_bytes()
        require(hashlib.sha256(raw).hexdigest() == window["sha256"], "window digest mismatch")
        report = json.loads(raw)
        reduced = quality.reduce_clip(report)
        require(reduced["positions"] == end-start and reduced["temporal"] is not None
                and type(window["passed"]) is bool and reduced["k4_pass"] is window["passed"],
                "window size, temporal detail or verdict mismatch")
        batch = report["frames"]
        if out:
            left, right = out[-1], batch[0]
            require(left["plane_psnr_db"] == right["plane_psnr_db"] and all(
                left["quality"][k] == right["quality"][k] for k in ("peak_code", "peak_sample")),
                "different picture measurements in overlap")
        out.extend(batch[1 if out else 0:])
    metrics = record["metrics"]
    require(len(out) == record["clip"]["committed"] == metrics["positions"] > 0, "incomplete timeline")
    require(all(w["passed"] for w in record["windows"]) is record["all_windows_pass"], "wrong verdict")
    if "pictures" in record:
        series = record["pictures"]
        require(len(series) == len(out), "incomplete picture identities")
        picture_identity.validate(series)
        for i, frame in enumerate(out):
            frame["nv12_sha256"] = series[i]
            if i:
                held = series[i][0] == series[i-1][0]
                drift = series[i][1] != series[i-1][1]
                q = frame["quality"]
                require(held == q["source_held"] and (not held or drift == any(q["residual_delta_rms"])),
                        "picture identities contradict K4 hold")
    return out


def match(plan, rows, pair):
    """Bind both validation decodes to every measured version, not just the original."""
    case, = plan["spec"]["cases"]
    point = screen._size_point((plan, rows), case["extent"][1], seeded=len(plan["spec"]["arms"]) == 3)
    first = rows[0]
    level = "api+shader" if first["host"] == "mini" else "on"
    require(first["arm"] == "redraw" and pair["index"] == first["index"] and pair["validation_level"] == level
            and pair["hold"] == first["validated_run"] and all(pair[k] == first[k] for k in
            ("host", "device", "driver", "boot", "commit", "binary", "parity_ref", "plan_sha256")),
            "different validation")
    for row in rows:
        require(tuple(map(revision._policy, row["files"])) == revision.POLICIES[row["arm"]], "wrong policy")
        for phase, clip in zip(PHASES, row["files"], strict=True):
            checked = pair[phase]["clip"]
            # The container may differ even when the full decode is identical.
            require(checked["cache"] is False and clip["device"] == first["device"] and all(
                clip[k] == checked[k] for k in ("package_hash", "keys_sha256", "decoded_sha256", "device",
                                             "preset_key", "render_epoch", "extent", "rate", "preset", "codec",
                                             "sink", "drained", "committed")), "different validation clip")
    return point["observations_sha256"]


def extract(collection, directory):
    """Read trusted revision-collect output and its validation's decode-quality directory."""
    plan = json.loads((collection/"plan.json").read_bytes())
    rows = list(map(json.loads, (collection/"observations.jsonl").read_text().splitlines()))
    pair = json.loads((directory/"pair.json").read_bytes())
    digest = match(plan, rows, pair)
    record = {k: rows[0][k] for k in ("device", "driver", "binary", "commit", "case", "plan_sha256",
                                      "quiet_run", "validated_run", "parity_ref")}
    takes = []
    for row in rows:
        take = {k: row[k] for k in ("index", "arm", "first_ns", "wall_ns", "busy_cpus", "file_stages",
                                    "revision_work")}
        take["files"] = [{k: clip[k] for k in ("review_clip_sha256", "file_bytes", "sources", "readbacks",
                                              "cache_readback_bytes", "distinct_keys", "key_runs")}
                         for clip in row["files"]]
        takes.append(take)
    probe = rows[0]["verified_original"]
    verification = {k: probe[k] for k in ("file_ns", "verified_ns", "stages")}
    verification["file_sha256"] = probe["video"]["review_clip_sha256"]
    data, versions = {}, {}
    for phase in PHASES:
        version = pair[phase]
        data[phase] = frames(directory/phase, version)
        versions[phase] = {k: version[k] for k in ("clip", "source_sha256", "decoded_nv12_sha256",
                                                  "windows", "all_windows_pass")}
    if any("pictures" in pair[p] for p in PHASES):
        require(all("pictures" in pair[p] for p in PHASES), "missing picture series for one version")
        record["picture_changes"] = picture_identity.changes(*(pair[p]["pictures"] for p in PHASES))
    blob = gzip.compress(json.dumps(data, separators=(",", ":"), allow_nan=False).encode(), mtime=0)
    record.update(observations_sha256=digest, takes=takes, verification=verification, versions=versions,
                  frame_metrics_sha256=hashlib.sha256(blob).hexdigest())
    return record, blob


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("collection", type=Path)
    parser.add_argument("decode_quality", type=Path)
    parser.add_argument("output", type=Path, help="new directory outside the gate records")
    args = parser.parse_args()
    receipt, raw = extract(args.collection, args.decode_quality)
    args.output.mkdir()
    (args.output/"frames.json.gz").write_bytes(raw)
    (args.output/"receipt.json").write_text(json.dumps(receipt, indent=2, allow_nan=False)+"\n")
