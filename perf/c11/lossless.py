"""Offline checks for the matched FFV1 original/edit experiment. No launch or oracle."""
import re

ARMS = {"monolithic": ("monolithic", 0),
        **{f"{name}-{cut}": (name, cut) for name in ("closed", "selected") for cut in (6, 12)}}
COUNTS = ("part_count reused_parts encoder_starts encoded_positions decoder_starts decoder_opens "
          "decoded_positions new_readback_bytes pipe_bytes decoded_source_bytes file_bytes").split()
IDENTITY = ("package_sha256 keys_sha256 description_sha256 decoded_sha256 staged_sha256").split()


def _require(condition, reason):
    if not condition:
        raise ValueError("lossless: " + reason)


def _digest(s):
    return isinstance(s, str) and re.fullmatch(r"[0-9a-f]{64}", s)


def _uint(n):
    return type(n) is int and n >= 0


def selected(case):
    """A revision case that declares FFV1 takes this protocol; other readback cases do not."""
    return case["suite"] == "revision" and case.get("codec") == "ffv1"


def check_plan(case, spec):
    _require(selected(case) and case["endpoint"] == "file" and case.get("layout") in ("rgba8", "nv12")
             and _uint(case.get("source_start")), "need a clipped lossless revision")
    _require(case["sink"] == "readback" and case["cache"] == "cold-then-revise",
             "need readback sink and a cold-then-revise cache")
    _require(spec["mode"] == "same-executable" and all(a in ARMS for a in spec["arms"]),
             "unknown policy or different builds")
    rate = case.get("rate")
    _require(isinstance(rate, list) and len(rate) == 2 and all(_uint(n) and n for n in rate),
             "invalid rate")
    if case["layout"] == "nv12":
        _require(all(n % 2 == 0 for n in case["extent"]), "odd NV12 extent")
    packages = case.get("package_sha256")
    _require(isinstance(packages, list) and len(packages) == 2 and all(map(_digest, packages)),
             "pin both packages")


def _check_file(case, arm, phase, f):
    policy, cut = ARMS[arm]
    n = case["frames"]
    _require(f.get("parity") is True and f.get("drained") is True, "unverified output")
    _require(all(f.get(k) == case[k] for k in
                 ("extent", "rate", "layout", "sink", "codec", "source_start", "preset", "steps"))
             and type(f["steps"]) is int and f["steps"] > 0 and isinstance(f["preset"], str) and f["preset"]
             and f.get("committed") == n and f.get("package_sha256") == case["package_sha256"][phase]
             and f.get("policy") == policy and f.get("part_frames") == cut, "wrong input, output or policy")
    _require(all(_digest(f.get(k)) for k in [*IDENTITY, "review_clip_sha256", "render_epoch", "preset_key"]),
             "missing file identity")
    _require(all(_uint(f.get(k)) for k in COUNTS) and f["file_bytes"], "invalid counters")
    w, h = case["extent"]
    frame = w*h*(8 if case["layout"] == "rgba8" else 3)//2
    encoded, decoded = f["encoded_positions"], f["decoded_positions"]
    _require(f["pipe_bytes"] == encoded*frame and f["decoded_source_bytes"] == decoded*frame,
             "unaccounted raw frames")
    size = cut or n
    count = (n+size-1)//size
    copied = f["reused_parts"]
    _require(f["part_count"] == count and copied <= count and (not copied or (phase and cut)),
             "wrong part count or uncharged original")
    # Only the final part can be short. It may be copied or encoded.
    fresh = count-copied
    _require(encoded <= n and (encoded == fresh*size or (fresh and encoded == n-copied*size)),
             "inconsistent encoded positions")
    _require(bool(encoded) == bool(f["encoder_starts"]), "missing or unexpected encoder")
    # A fresh root, a whole redraw, or encoded closed positions need new pictures. Staged holds
    # and discarded attempts move the total off the encoded count, so only a floor is checked.
    if not phase or policy == "monolithic" or (policy == "closed" and encoded):
        _require(f["new_readback_bytes"] >= frame, "missing fresh readback")
    # Failed starts and opens of a successful fallback count, even with no output.
    starts, opens = f["decoder_starts"], f["decoder_opens"]
    _require((not starts and not opens and not decoded) or
             (policy == "selected" and phase and (starts or not opens) and (opens or not decoded)),
             "unaccounted old source")


def validate(case, rows):
    reference = {}
    check = rows[0].get("validated_run")
    quiet = rows[0]["hold"]
    for r in rows:
        _require(r.get("quiet_run") == r["hold"] == quiet and isinstance(check, str) and check.strip()
                 and r.get("validated_run") == check != quiet, "missing or mixed gate attestations")
        _require(isinstance(r.get("files"), list) and len(r["files"]) == 2, "need original and edit")
        for phase, f in enumerate(r["files"]):
            _check_file(case, r["arm"], phase, f)
            for k in ["render_epoch", "preset_key"]:
                _require(reference.setdefault(k, f[k]) == f[k], "settings changed")
            identity = tuple(f[k] for k in IDENTITY)
            _require(reference.setdefault(phase, identity) == identity, "input or decoded pictures changed")


def totals(rows):
    return {phase: {k: sum(r["files"][i][k] for r in rows) for k in COUNTS}
            for i, phase in enumerate(("first", "edit"))}
