"""Experiment pin only: enforce complete and distinct cube store paths."""
from fractions import Fraction
import json
import math
import subprocess

if __package__:
    from . import delivery, evidence, suite
else:
    import delivery
    import evidence
    import suite

require = evidence.require
WRITERS = ("sync-store", "async-store")
PHASES = ("first", "edit")


def counters(log, arm):
    """Two encode receipts from the daemon; never infer the path from an env var."""
    prefix = "C11 store: "
    stats = [json.loads(line[len(prefix):]) for line in log.splitlines() if line.startswith(prefix)]
    check_stats(stats, arm)
    return stats


def check_stats(stats, arm):
    expected = [121, 120] if arm in WRITERS else [0, 0]
    for rec, n in zip(stats, expected, strict=True):
        require(rec["route"] == arm and rec["errors"] == 0 and rec["stored"] == n
                and rec["deferred"] == (n if arm == "async-store" else 0)
                and type(rec["full_waits"]) is int and rec["full_waits"] >= 0
                and (arm == "async-store" or rec["full_waits"] == 0),
                "wrong store path, fallback or partial publication")
        for k in ("hash_ms", "zstd_ms", "write_ms", "push_wait_ms", "publish_ms", "finish_wait_ms"):
            require(math.isfinite(rec[k]) and rec[k] >= 0, "invalid writer cost")


def check_hits(meta, clip):
    frames = meta["frames"]
    require(meta["format"] == "palladion.encode/0" and meta["sink"] == "nv12"
            and [meta["width"], meta["height"]] == clip["extent"]
            and Fraction(meta["rate"]) == Fraction(*clip["rate"])
            and len(frames) == clip["committed"] == 180
            and all(meta[k] == clip[k] for k in ("preset_key", "render_epoch")),
            "different replay settings")
    keys = [f["render_key"] for f in frames]
    require(len(set(keys)) == 121 and evidence.digest(keys) == clip["keys_sha256"], "different ordered cache keys")
    for i, f in enumerate(frames):
        source = "reused" if i and keys[i] == keys[i-1] else "cached"
        require(f["frame"] == i and f["source"] == source, "incomplete cache replay")


def replay(folder, env):
    """Validation only, after both files. Reuse the exact hardware take's daemon and cache."""
    result = {}
    for phase in PHASES:
        source = folder/phase
        raw = folder/(phase+".nv12")
        subprocess.run([suite.BIN/"palladion", "encode", source/"scene.pldn", "--sink", "nv12",
                        "--size", "3840x2160", "--preset", "master-1080p", "--out", raw],
                       env=env, check=True, capture_output=True)
        require(raw.stat().st_size == 180*3840*2160*3//2, "short cache replay")
        result[phase] = delivery._clip_digest(raw)
        raw.unlink()
    return result


def check_take(folder, arm, files, work, validate):
    writing = arm in WRITERS
    require(work == dict(prior_keys=1, prior_cache_hits=int(writing), changed_positions=149),
            "different cube revision or missed prior key")
    for i, (phase, clip) in enumerate(zip(PHASES, files, strict=True)):
        hits = int(writing and i == 1)
        require(clip["distinct_keys"] == clip["key_runs"] == 121
                and clip["sources"].get("cached", 0) == hits
                and clip["sources"]["rendered"] == 121-hits and clip["sources"]["reused"] == 59
                and clip["readbacks"] == (121-hits if writing else 0), "different cube work")
        if validate and writing:
            check_hits(json.loads((folder/(phase+".nv12.json")).read_bytes()), clip)
    return counters((folder/"daemon.log").read_text(), arm)


def match_replays(pair, checks):
    expected = {phase: pair[phase]["source_sha256"] for phase in PHASES}
    require(checks == {arm: expected for arm in WRITERS}, "cache replay differs from direct NV12")
