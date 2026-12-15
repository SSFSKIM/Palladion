"""A historical file-rate alert, not a paired comparison or regression attribution."""
import re

if __package__:
    from . import evidence
else:
    import evidence

require = evidence.require


def _series(plan, rows):
    report = evidence.judge(plan, rows)
    require(not report["gaps"], "incomplete or invalid sitting")
    pair, = report["comparisons"]
    require(pair["provenance"] == "implementation" and pair["case"]["cache"] == "cold-then-revise"
            and pair["control"] == "redraw" and pair["candidate"] == "write-cache"
            and plan["spec"]["mode"] == "same-executable", "expected the paired revision pilot")
    first = rows[0]
    evidence._text(first, "validated_run quiet_run")
    require(first["validated_run"] != first["quiet_run"] and all(
        r["hold"] == r["quiet_run"] == first["quiet_run"] and r["validated_run"] == first["validated_run"]
        for r in rows), "missing gate confirmation")
    # Render keys include an epoch that changes with the build. Match the
    # scene, preset and decoded pictures, not a build-specific key or MP4.
    signatures = set()
    for row in rows:
        video = row["files"][0]
        signature = tuple(video[k] for k in ("package_hash", "preset_key", "decoded_sha256"))
        require(all(re.fullmatch(evidence.SHA, k) for k in signature) and video["codec"] == "hevc",
                "missing original identity")
        signatures.add(signature)
    require(len(signatures) == 1, "inconsistent original")
    data = pair["control_counters"]["direct_encode"]
    require(data["takes"] >= 4, "need at least four original files")
    return dict(data, observations_sha256=report["observations_sha256"],
                **{k: first[k] for k in ("quiet_run", "validated_run", "sitting", "binary")}), signatures.pop()


def compare(base, head):
    a, key_a = _series(*base)
    b, key_b = _series(*head)
    require(evidence.digest(base[0]) == evidence.digest(head[0]), "different plans")
    require(key_a == key_b, "input, preset or decoded output differs")
    before, after = base[1][0], head[1][0]
    identity = {k: before[k] for k in ("host", "boot", "device", "driver")}
    require(all(after[k] == v for k, v in identity.items()), "different machine or boot")
    require(all(a[k] != b[k] for k in ("commit", "sitting", "quiet_run", "validated_run")),
            "need two separately checked commits")
    left, right = a["elapsed_ns"], b["elapsed_ns"]
    lo, hi = min(right)-max(left), max(right)-min(left)
    signal = "slower: remeasure" if lo > 0 else "faster: remeasure" if hi < 0 else "overlap"
    return dict(provenance="unpaired direct-file screen only", signal=signal, change_range_ns=[lo, hi],
                case=before["case"], base=a, head=b, **identity)
