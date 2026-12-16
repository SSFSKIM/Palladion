"""C11 comparisons. No clock or machine access; the plan is replayable offline."""
import hashlib
import json
import math
import re
from collections import defaultdict
from statistics import median

if __package__:
    from . import interaction, lossless, stages
else:
    import interaction
    import lossless
    import stages

PLAN = "palladion.c11.plan/1"
OBS = "palladion.c11.observation/1"
REPORT = "palladion.c11.report/1"
SHA = r"[0-9a-f]{64}"
DELIVERY_ENDPOINTS = ("file", "sheet", "pick", "master")


def require(test, message):
    if not test:
        raise ValueError(message)


def digest(value):
    raw = json.dumps(value, allow_nan=False, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(raw.encode()).hexdigest()


def _text(row, fields):
    for key in fields.split():
        require(isinstance(row.get(key), str) and row[key].strip(), f"missing or empty {key}")


def _positive(value):
    return type(value) is int and value > 0


# Whole A1 chapters, including their individual shots, are neither
# training projects nor independent holdouts.
ANCHORS = {"precalc-unit-circle", "ap2-u15c01-blackbody-photoelectric", "calcab-u8c05-disc-method"}


def _cases(cases):
    require(isinstance(cases, list) and cases, "no cases")
    partitions = {}
    names = set()
    for c in cases:
        _text(c, "name workload project split suite preset endpoint method sink cache input_sha256")
        require(c["name"] not in names, "duplicate case")
        names.add(c["name"])
        require(re.fullmatch(SHA, c["input_sha256"]), "missing workload fingerprint")
        if c["project"] in ANCHORS:
            require(c["split"] == "anchor", "reserved A1 anchor project")
        else:
            require(c["split"] in ("holdout", "development"), "unknown split")
        for key in ("project", "input_sha256"):
            prior = partitions.setdefault((key, c[key]), c["split"])
            require(prior == c["split"], f"{key} crosses splits")
        require(c["suite"] in ("mechanism", "representative", "adversarial", "revision", "production"),
                "unknown suite")
        require(c["method"] in ("wall", "whole-node", "bracket", "slope"), "unknown method")
        if c["endpoint"] in DELIVERY_ENDPOINTS or c["suite"] in ("revision", "production"):
            require(c["method"] == "wall", "delivery requires wall time")
        require(all(_positive(c[k]) for k in ("frames", "steps")), "invalid workload counts")
        require(_positive(c.get("budget_bytes")) or
                (c.get("budget") == "engine-default" and "budget_bytes" not in c), "missing budget")
        require(len(c["extent"]) == 2 and all(map(_positive, c["extent"])), "invalid extent")
        if "requests" in c:
            interaction.schedule(c)


def _contrasts(spec):
    control, *others = spec["arms"]
    pairs = [(control, name) for name in others]
    extra = spec.get("extra_pairs", [])
    require(isinstance(extra, list), "expected a list of additional comparisons")
    for pair in extra:
        require(isinstance(pair, list) and len(pair) == 2 and pair[0] != pair[1]
                and all(name in others for name in pair) and tuple(pair) not in pairs
                and tuple(reversed(pair)) not in pairs, "invalid or duplicate comparison")
        pairs.append(tuple(pair))
    return pairs


def make_plan(spec):
    _text(spec, "host")
    _cases(spec["cases"])
    arms = spec["arms"]
    require(isinstance(arms, list) and len(arms) >= 2 and len(set(arms)) == len(arms)
            and all(isinstance(a, str) and a.strip() for a in arms), "need distinct arms, control first")
    _contrasts(spec)
    mode = spec.get("mode", "shuffled")
    require(mode in ("same-executable", "shuffled"), "unknown comparison mode")
    shuffled = mode == "shuffled"
    if shuffled:
        seeds = spec.get("seeds", list(range(1, 13)))
        require(isinstance(seeds, list) and len(seeds) >= 12 and len(set(seeds)) == len(seeds)
                and all(_positive(s) and s < 2**32 for s in seeds), "need >=12 distinct lld seeds per arm")
    else:
        require("seeds" not in spec, "fixed binary cannot supply a link distribution")
        seeds = [None]
    reps = spec.get("repetitions", 1 if shuffled else len(arms))
    require(_positive(reps), "invalid repetitions")
    jobs = []
    for case in spec["cases"]:
        if lossless.selected(case):
            lossless.check_plan(case, spec)
        for i, seed in enumerate(seeds):
            for rep in range(reps):
                shift = (i + rep) % len(arms)
                order = arms[shift:] + arms[:shift]
                for rev in (0, 1):
                    for arm in (reversed(order) if rev else order):
                        jobs.append(dict(index=len(jobs), case=case, arm=arm, block=2*(i*reps + rep)+rev,
                                         seed=seed, repetition=rep, link_mode="lld-shuffled" if shuffled else "fixed"))
                        if "requests" in case:
                            jobs[-1]["trial_order"] = interaction.order(jobs[-1]["block"])
    return dict(format=PLAN, spec=spec, jobs=jobs)


def _check(row, job, pin):
    require(row["format"] == OBS and row["plan_sha256"] == pin, "wrong format or plan digest")
    require(digest({k: row[k] for k in job}) == digest(job), "wrong job or case")
    require(row["validation"] is False, "validation enabled or not established")
    require(row["dirty"] is False, "dirty measurement")
    require(row["provenance"] in ("implementation", "spike harness"), "unknown producer")
    _text(row, "host boot sitting hold driver commit binary actual_route")
    if "device" in row:
        _text(row, "device")
    require(re.fullmatch(SHA, row["binary"]) and re.fullmatch(r"[0-9a-f]{40}", row["commit"]), "bad pin")
    if row["success"] is not True:
        return "job failed"
    require(row["parity"] is True, "output differs")
    _text(row, "parity_ref")
    case = job["case"]
    require(_positive(row["wall_ns"]), "invalid wall interval")
    if case["cache"] == "cold-then-revise":
        require(case["endpoint"] == "file" and _positive(row.get("first_ns")), "missing first-file interval")
    require(_positive(row["committed"]) and row["committed"] == case["frames"] and row["drained"] is True,
            "short or undrained output")
    if case["method"] == "wall":
        require(row["profiled"] is False, "profiling changes wall time")
    else:
        require(_positive(row["gpu_ns"]), "missing GPU interval")
        if case["method"] == "bracket" and row["host"] == "mini" and row["gpu_ns"] < 90_000:
            return "short Metal bracket; measure a slope"
        if case["method"] == "slope":
            require(_positive(row["extra_work"]) and _positive(row["control_ns"]), "missing slope control")
    if row["alone"] is not True:
        return "foreign load"
    if row["actual_route"] != job["arm"]:
        return "fallback to " + row["actual_route"]
    cpu_only = (case["sink"] == "cpu-only" and case["method"] == "wall"
                and case["endpoint"] not in DELIVERY_ENDPOINTS)
    if not cpu_only and "device" not in row:
        return "missing device"
    return None


def _metric(row):
    method = row["case"]["method"]
    if method == "slope":
        # Never discard a negative marginal cost. Do not turn one into throughput.
        return (row["gpu_ns"] - row["control_ns"]) / row["extra_work"]
    return row["wall_ns"] if method == "wall" else row["gpu_ns"]


def _direct_encode(rows):
    """The pilot's first, uncached files, not the edits or their cache-writing controls."""
    frames = rows[0]["case"]["frames"]
    rendered, reused, times = [], [], []
    for r in rows:
        original, _ = r["files"]
        sources = original["sources"]
        draws, repeats = sources.get("rendered", 0), sources.get("reused", 0)
        require(original["cache"] is False and original["drained"] is True and original["readbacks"] == 0
                and _positive(draws) and type(repeats) is int and repeats >= 0 and not sources.get("cached", 0)
                and original["committed"] == frames == draws + repeats, "not a fresh direct encode")
        rendered.append(draws)
        reused.append(repeats)
        times.append(r["first_ns"])
    total = frames*len(rows)
    result = dict(commit=rows[0]["commit"], takes=len(rows), elapsed_ns=times, rendered=rendered,
                  reused=reused, committed=total, fps=total*1e9/sum(times))
    first = rows[0]
    if first["case"].get("verified_original"):
        require([i for i, r in enumerate(rows) if "verified_original" in r] == [0],
                "need one verified original")
        probe = first["verified_original"]
        require(probe["validation"] is False and probe["driver"] == first["driver"]
                and probe["device"] == first["device"] and _positive(probe["file_ns"])
                and _positive(probe["verified_ns"]) and probe["verified_ns"] >= probe["file_ns"],
                "invalid verification probe")
        # The container's hash and size may differ. The decoded pictures may not.
        video = probe["video"]
        same = ("device sink preset extent rate cache package_hash render_epoch preset_key readbacks "
                "sources committed drained decoded_sha256 keys_sha256 codec").split()
        require(all(video[k] == first["files"][0][k] for k in same)
                and re.fullmatch(SHA, video["review_clip_sha256"]), "verified original changed")
        result["verified_original"] = probe
    return result


def _stats(rows):
    counters = {}
    if lossless.selected(rows[0]["case"]):
        counters["lossless"] = lossless.totals(rows)
    if "requests" in rows[0]["case"]:
        counters["interaction"] = interaction.summarize(rows)
    if all("first_ns" in r for r in rows):
        require(all(_positive(r["first_ns"]) for r in rows), "invalid first-file interval")
        if rows[0]["case"]["cache"] == "cold-then-revise" and rows[0]["arm"] == "redraw":
            counters["direct_encode"] = _direct_encode(rows)
        counters["first_ns_median"] = median(r["first_ns"] for r in rows)
        counters["two_files_ns_median"] = median(r["first_ns"] + r["wall_ns"] for r in rows)
    for field in ("pick_ns", "sheet_ns"):
        if all(field in r for r in rows):
            values = sorted(t for r in rows for t in r[field])
            require(values and all(map(_positive, values)), "bad latency sample")
            counters[field] = dict(n=len(values), p50=median(values), p95=values[math.ceil(.95*len(values))-1])
    for field in ("retries", "views_needed", "views_recorded", "draws_needed", "draws_recorded", "fallbacks"):
        if all(field in r for r in rows):
            require(all(type(r[field]) is int and r[field] >= 0 for r in rows), "invalid counter")
            counters[field] = sum(r[field] for r in rows)
    if all("peak_bytes" in r for r in rows):
        classes = set(rows[0]["peak_bytes"])
        require(all(set(r["peak_bytes"]) == classes for r in rows), "different memory classes")
        require(all(type(n) is int and n >= 0 for r in rows for n in r["peak_bytes"].values()), "bad peak")
        counters["peak_bytes"] = {k: max(r["peak_bytes"][k] for r in rows) for k in sorted(classes)}
    return counters


def _distribution(rows, metric):
    per_seed = defaultdict(list)
    for row in rows:
        per_seed[row["seed"]].append(metric(row))
    return [median(v) for v in per_seed.values()]


def _estimate(control, candidate, metric):
    shuffled = control[0]["link_mode"] == "lld-shuffled"
    if shuffled:
        a, b = _distribution(control, metric), _distribution(candidate, metric)
        # Deliberately conservative descriptive comparison; no distributional assumptions.
        lower, upper = min(a)-max(b), max(a)-min(b)
    else:
        # A rotation and its mirror form one block pair. Drift linear in order cancels.
        def mirrored(rows):
            return [(metric(l) + metric(r))/2 for l, r in zip(rows[::2], rows[1::2], strict=True)]
        a, b = mirrored(control), mirrored(candidate)
        mirror = [x-y for x, y in zip(a, b, strict=True)]
        lower, upper = min(mirror), max(mirror)
    status = "faster" if lower > 0 else "slower" if upper < 0 else "indistinguishable"
    entry = dict(status=status, difference_range_ns=[lower, upper],
                 control_ns=median(a), candidate_ns=median(b))
    if shuffled:
        entry.update(seeds=list(dict.fromkeys(r["seed"] for r in control)),
                     control_seed_medians=a, candidate_seed_medians=b)
    if control[0]["case"]["method"] != "slope":
        entry["speedup"] = median(a)/median(b)
    return entry


def _delivery(committed, elapsed_ns):
    return dict(committed=committed, elapsed_ns=elapsed_ns, fps=committed*1e9/elapsed_ns)


def _pair(case, control, candidate):
    entry = dict(case=case, method=case["method"], control=control[0]["arm"], candidate=candidate[0]["arm"],
                 provenance=control[0]["provenance"], host=control[0]["host"], sitting=control[0]["sitting"],
                 pairs=len(control), projects=1, control_counters=_stats(control), candidate_counters=_stats(candidate),
                 **_estimate(control, candidate, _metric))
    if "requests" in case:
        reason = interaction.mismatch(entry["control_counters"]["interaction"],
                                      entry["candidate_counters"]["interaction"])
        if reason:
            entry.pop("speedup")
            entry["status"] = reason
    if case["cache"] == "cold-then-revise":
        # Sum within each take, before either mirroring or reducing across link placements.
        entry["first_file"] = _estimate(control, candidate, lambda r: r["first_ns"])
        entry["two_files"] = _estimate(control, candidate, lambda r: r["first_ns"] + r["wall_ns"])
        if any("file_stages" in r for r in control+candidate):
            require(all(set(r.get("file_stages", {})) == {"first", "edit"} for r in control+candidate),
                    "incomplete file stages")
            for arm, rows in (("control", control), ("candidate", candidate)):
                entry[arm + "_counters"]["file_stages"] = {
                    phase: stages.summarize((r["file_stages"][phase], r[key]) for r in rows)
                    for phase, key in (("first", "first_ns"), ("edit", "wall_ns"))}
    if case["endpoint"] in ("file", "master"):
        # Throughput includes stalls outside the typical take. Preserve the
        # median-based comparison above for layout and order sensitivity.
        for arm, rows in (("control", control), ("candidate", candidate)):
            counters = entry[arm + "_counters"]
            committed = sum(r["committed"] for r in rows)
            elapsed = sum(r["wall_ns"] for r in rows)
            counters["delivery"] = _delivery(committed, elapsed)
            entry[arm + "_fps"] = counters["delivery"]["fps"]
            if case["cache"] == "cold-then-revise":
                first = sum(r["first_ns"] for r in rows)
                counters["first_file_delivery"] = _delivery(committed, first)
                counters["two_files_delivery"] = _delivery(2*committed, first + elapsed)
    return entry


def judge(plan, rows):
    spec = plan["spec"]
    pin = digest(plan)
    require(digest(make_plan(spec)) == pin, "modified plan")
    jobs = plan["jobs"]
    accepted = defaultdict(lambda: defaultdict(list))
    problems = defaultdict(list)
    layouts, builds = {}, {}
    seen = set()
    previous = -1
    for row in rows:
        i = row["index"]
        require(type(i) is int and previous < i < len(jobs), "unexpected, duplicate or out-of-order job")
        previous = i
        seen.add(i)
        job = jobs[i]
        name = job["case"]["name"]
        reason = _check(row, job, pin)
        if row["host"] != spec["host"]:
            reason = "different host"
        if reason:
            problems[name].append(dict(index=i, reason=reason))
            continue
        arm = row["arm"] if row["seed"] is not None else None
        require(builds.setdefault(arm, row["commit"]) == row["commit"], "different commits for one arm")
        key = arm, row["seed"]
        require(layouts.setdefault(key, row["binary"]) == row["binary"], "binary changed")
        accepted[name][row["arm"]].append(row)
    require(len(set(layouts.values())) == len(layouts), "duplicate binary for distinct links")
    for j in jobs:
        if j["index"] not in seen:
            problems[j["case"]["name"]].append(dict(index=j["index"], reason="missing"))
    pairs = []
    contrasts = _contrasts(spec)
    for case in spec["cases"]:
        name = case["name"]
        group = accepted[name]
        environments = {(r["boot"], r["sitting"], r.get("device"), r["driver"], r["provenance"])
                        for arm in group.values() for r in arm}
        if len(environments) > 1:
            problems[name].append(dict(reason="different boot, sitting, device, driver or provenance"))
        if len({r["parity_ref"] for arm in group.values() for r in arm}) > 1:
            problems[name].append(dict(reason="different parity reference"))
        if name not in problems:
            if lossless.selected(case):
                lossless.validate(case, [r for arm in group.values() for r in arm])
            pairs.extend(_pair(case, group[a], group[b]) for a, b in contrasts)
    return dict(format=REPORT, plan_sha256=pin, observations_sha256=digest(rows),
                expected=len(jobs), observed=len(seen), gaps=dict(problems), comparisons=pairs)
