"""Reduce existing K4 comparisons. No new decoder, quality cutoff or speed inference."""
import hashlib
import math
import re

if __package__:
    from .evidence import require
else:
    from evidence import require


def _number(v):
    return type(v) in (int, float) and math.isfinite(v) and v >= 0


def reduce_clip(report, reused=None):
    frames = report["frames"]
    n = len(frames)
    require(report["tool"] == "pld-compare" and report["mode"] == "yuv" and n > 0
            and report["timestamps_equal"] is True and all(report[k] == n for k in
            ("source_frames", "decoded_frames", "source_timestamps", "decoded_timestamps")), "unmatched timeline")
    db = [f["plane_psnr_db"] for f in frames]
    require(all(len(t) == 3 and all(v is None or _number(v) for v in t) for t in db), "bad plane PSNR")
    minimum = min((x for t in db for x in t if x is not None), default=None)
    require(report["min_plane_psnr_db"] == minimum and report["bit_exact"] is (minimum is None),
            "inconsistent K4 summary")
    if reused is not None:
        require(all(0 < i < n for i in reused) and reused == sorted(set(reused)), "invalid reused positions")
    planes = {}
    for p, name in enumerate("YUV"):
        finite = [(t[p], i) for i, t in enumerate(db) if t[p] is not None]
        worst, position = min(finite, default=(None, None))
        # K4 uses the same peak and plane dimensions for every position. Identical planes
        # contribute zero error but still count in the denominator.
        power = math.fsum(10**(-v/10) for v, _ in finite)/n
        planes[name] = dict(pooled_db=-10*math.log10(power) if finite else None,
                            identical=n-len(finite), worst_db=worst, worst_position=position)
    checks = report.get("checks", [])
    result = dict(positions=n, planes=planes, k4_checks=checks, k4_pass=report["pass"] if checks else None,
                  temporal=None,
                  reused_transitions=len(reused) if reused is not None else None,
                  reused_psnr_changes=None if reused is None else [i for i in reused if db[i] != db[i-1]])
    detail = [f["quality"] for f in frames if "quality" in f]
    if not detail:
        return result
    require(len(detail) == n, "partial quality detail")
    for i, q in enumerate(detail):
        delta = q["residual_delta_rms"]
        require(len(delta) == 3 and (all(_number(v) and v <= 510 for v in delta) if i else delta == [None]*3)
                and (type(q["source_held"]) is bool if i else q["source_held"] is None), "invalid temporal detail")
        require(all(len(q[k]) == 3 and all(type(v) is int and v >= 0 for v in q[k])
                    for k in ("peak_code", "peak_sample")) and max(q["peak_code"]) <= 255, "invalid peak")
    holds = [i for i, q in enumerate(detail) if q["source_held"]]
    temporal = {}
    for p, name in enumerate("YUV"):
        peak = max(range(n), key=lambda i: detail[i]["peak_code"][p])
        code = detail[peak]["peak_code"][p]
        planes[name].update(peak_code=code, peak_position=peak if code else None,
                            peak_sample=detail[peak]["peak_sample"][p] if code else None)
        values = [q["residual_delta_rms"][p] for q in detail[1:]]
        high = max(values, default=None)
        temporal[name] = dict(rms=math.sqrt(math.fsum(v*v for v in values)/len(values)) if values else None,
                              worst_rms=high, worst_position=1+values.index(high) if high else None)
    result["temporal"] = dict(planes=temporal, source_holds=len(holds),
                              held_drift_positions=[i for i in holds if any(detail[i]["residual_delta_rms"])])
    return result


def identify(report, raw, option):
    """Bind one option to its comparison bytes. The producer still owns matching the actual clips."""
    digest = hashlib.sha256(raw).hexdigest()
    if option is not None:
        for name in ("preset", "output_kind", "dither", "codec"):
            require(isinstance(option[name], str) and option[name].strip(), "missing delivery setting")
        for name in ("source_sha256", "review_clip_sha256", "preset_key"):
            require(re.fullmatch(r"[0-9a-f]{64}", option[name]), "invalid clip identity")
        require(option["positions"] == report["positions"] and option["comparator_sha256"] == digest,
                "different comparison or timeline")
        require(option["reference_format"] in ("nv12", "yuv420p"), "need an 8-bit plane reference")
        require(isinstance(option["encoder_settings"], dict) and option["encoder_settings"], "missing active settings")
    return dict(report, comparator_sha256=digest, option=option)
