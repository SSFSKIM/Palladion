"""Untimed, same-binary accounting for cross-position reuse, separate from delivery clocks."""
import re

if __package__:
    from . import evidence
else:
    import evidence

require = evidence.require


def _count(n):
    return type(n) is int and n >= 0


def _counts(d):
    require(isinstance(d, dict) and all(isinstance(k, str) and k.strip() and _count(v)
                                       for k, v in d.items()), "invalid work or byte count")


def _complete(values, reduce):
    return reduce(values) if all(v is not None for v in values) else None


def _trace(row, enabled):
    evidence._text(row, "host boot sitting device driver parity_ref")
    require(re.fullmatch(evidence.SHA, row["binary"]) and re.fullmatch("[0-9a-f]{40}", row["commit"]),
            "missing pin")
    require(row["incremental"] is enabled and row["success"] is True and row["parity"] is True
            and type(row["validation"]) is bool, "need successful off/on pair with parity")
    require(row["storage"] in ("stored", "recycled"), "unknown storage")
    evidence._cases([row["case"]])
    frames = row["positions"]
    revision = row["case"]["cache"] == "cold-then-revise"
    size = row["case"]["frames"]
    require(len(frames) == (2*size if revision else size), "incomplete trace")
    if "peak_bytes" in row:
        _counts(row["peak_bytes"])
    for i, f in enumerate(frames):
        if revision:
            require(f.get("phase") == ("first" if i < size else "edit"),
                    "expected a full first file followed by a full edit")
        require(_count(f["position"]) and f["position"] == i and _count(f["source_position"])
                and f["schedule"] == row["storage"], "reordered frame or changed storage")
        evidence._text(f, "edit_id")
        for k in ("reserved_bytes", "retained_bytes", "retries"):
            require(k not in f or _count(f[k]), "invalid position counter")
        _counts(f["work"])
        _counts(f.get("retried", {}))
        require(all(n <= f["work"].get(k, -1) for k, n in f.get("retried", {}).items()),
                "discarded work not contained in recorded work")
    return dict(peak_bytes=row.get("peak_bytes"),
                peak_frame_charge=_complete([f.get("reserved_bytes") for f in frames], max),
                peak_retained_bytes=_complete([f.get("retained_bytes") for f in frames], max))


def _summary(left, right, keys):
    work = {}
    for key in keys:
        if any(key not in f["work"] for frames in (left, right) for f in frames):
            work[key] = None
            continue
        x, y = ([f["work"][key] for f in frames] for frames in (left, right))
        delta = [u-v for u, v in zip(x, y, strict=True)]
        work[key] = dict(control=sum(x), candidate=sum(y), avoided=sum(delta),
                         fewer_positions=sum(d > 0 for d in delta), more_positions=sum(d < 0 for d in delta),
                         control_retried=_complete([f.get("retried", {}).get(key) for f in left], sum),
                         candidate_retried=_complete([f.get("retried", {}).get(key) for f in right], sum))
    return dict(work=work, control=dict(retries=_complete([f.get("retries") for f in left], sum)),
                candidate=dict(retries=_complete([f.get("retries") for f in right], sum)))


def compare(control, candidate):
    a, b = _trace(control, False), _trace(candidate, True)
    identity = "host boot sitting device driver binary commit case parity_ref validation storage".split()
    context = {k: control[k] for k in identity}
    require(evidence.digest(context) == evidence.digest({k: candidate[k] for k in identity}),
            "different trace context")
    left, right = control["positions"], candidate["positions"]
    require(all((x["source_position"], x["edit_id"]) == (y["source_position"], y["edit_id"])
                for x, y in zip(left, right, strict=True)), "different position or edit sequence")
    keys = sorted({k for frames in (left, right) for f in frames for k in f["work"]})
    totals = _summary(left, right, keys)
    totals["control"].update(a)
    totals["candidate"].update(b)
    if context["case"]["cache"] == "cold-then-revise":
        n = context["case"]["frames"]
        totals["phases"] = dict(first=_summary(left[:n], right[:n], keys),
                                edit=_summary(left[n:], right[n:], keys))
    return dict(provenance="untimed work only", **context, **totals,
                traces_sha256=evidence.digest([control, candidate]))
