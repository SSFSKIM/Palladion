"""Private tangent revision control. No renderer, movie, cache lookup or publication.

tools/env python3 -B tangent_plan.py capture NEW.json [--build-dir BUILD]
python3 -IB tangent_plan.py replay NEW.json PAIR_SHA256 [--starts CUTS.json]
    [--device BEFORE_KEYS.json AFTER_KEYS.json]

Use a short private absolute TMPDIR for capture, with existing release tools.
Replay needs only the standard library. CUTS.json: {"before":[1800,...],
"after":[1800,...]} in absolute frame indices, exclusive end omitted.
All schedules are hypotheses, including those supplied by the caller.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

LO, HI = 1800, 2040
SHOT = "tangent"
SOURCE = "5fb65ba52cc804231281698cec84a0a9a115c59789a6f3c8daf6460bcacb9251"
CHANGE = ('Indicate(tangent, color=LIMIT_C, scale_factor=1.05',
          'Indicate(tangent, color=LIMIT_C, scale_factor=1.15')
FORMAT = "private.tangent/frame-keys-1"
PHASES = ("before", "after")


def need(ok, reason):
    if not ok:
        raise ValueError(reason)


def unique(pairs):
    obj = dict(pairs)
    need(len(obj) == len(pairs), "duplicate field")
    return obj


def load(data):
    return json.loads(data, object_pairs_hook=unique)


def pack(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"), allow_nan=False).encode()


def digest(data):
    return sha256(data).hexdigest()


def hex64(value):
    return isinstance(value, str) and re.fullmatch("[a-f0-9]{64}", value) is not None


def file_hash(path):
    h = sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def capture(build_dir, with_packages=None, *, original_only=False):
    # Only capture imports the warm tree. suite._build would evaluate all
    # 2,400 positions; suite.private_build chooses its own scratch parent.
    repo = Path(os.environ["PALLADION_ROOT"]).resolve(strict=True)
    tmp = Path(os.environ["TMPDIR"])
    need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
    build = (build_dir or repo/"build/release").resolve(strict=True)
    ir, daemon = build/"cpp/ir/pld-ir", build/"bin/palladiond"
    for tool in (ir, daemon):
        need(tool.is_file() and os.access(tool, os.X_OK), f"missing warm tool {tool}")
    sys.path.insert(0, str(repo/"perf/c11"))
    import suite
    need(suite.ROOT == repo and suite.SHOTS[SHOT][-2:] == CHANGE, "different tangent fixture")
    shot, = suite.catalog([SHOT])["shots"]
    need(shot["split"] == "development" and shot["inputs"][shot["script"]] == SOURCE,
         "different tangent source")
    result = dict(format=FORMAT, rate="30/1", steps=1, window=[LO, HI],
                  input_sha256=shot["edit_sha256"], ir_sha256=file_hash(ir))

    with TemporaryDirectory(prefix="tp-", dir=tmp.resolve()) as scratch:
        root = Path(scratch)
        rt = root/"r"
        rt.mkdir(mode=0o700)
        # The script, daemon socket, all job roots and daemon build-id
        # cache are private. No implicit daemon discovery outside this run.
        os.environ.update(PALLADION_RUNTIME_DIR=str(rt), PALLADION_DAEMON=str(daemon),
                          PALLADION_PLD_IR=str(ir),
                          PALLADION_CACHE_DIR=str(root/"cache"), PALLADION_BLOB_ROOT=str(root/"blobs"),
                          PALLADION_DAEMON_IDLE_EXIT="60", PALLADION_SELF_CHECK="1",
                          OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", MKL_NUM_THREADS="1",
                          PYTHONDONTWRITEBYTECODE="1", TMPDIR=str(root))
        sys.path.insert(0, str(repo/"python"))
        from palladion.client import Client
        client = Client(daemon=daemon)
        need(client.socket.parent == rt, "private daemon required")
        result["daemon_id"] = client.build_id
        script = suite.stage(shot, root)
        old = script.read_bytes()
        try:
            for phase in PHASES[:1] if original_only else PHASES:
                if phase == "after":
                    suite.edit(shot, script)
                    need(script.read_bytes() == old.replace(CHANGE[0].encode(), CHANGE[1].encode()),
                         "edit changed more than the pulse")
                out = root/phase
                sp.run([sys.executable, "-B", script, "--build", "--no-cache", "--out", out],
                       cwd=repo, stdout=sys.stderr, check=True, timeout=180)
                report = load((out/"report.json").read_bytes())
                job, = report["jobs"]
                need(report["status"] == 0 and job["job"] == "build" and job["ok"] is True and
                     job["frames"] == 2400 and job["rate"] == [30, 1], "wrong build or clock")
                package = out/"scene.pldn"
                verified = load(sp.check_output([ir, "verify", package], timeout=30))
                need(verified["package_hash"] == job["package_hash"], "build identity")
                args = [ir, "keys", package, "--frames", f"{LO}:{HI}", "--steps", "1"]
                forward = sp.check_output(args, timeout=60)
                reverse = sp.check_output([*args, "--reverse"], timeout=60)
                # Reverse evaluation still emits ascending rows. Compare
                # every field, including section and snapshot commitments.
                need(forward == reverse, "evaluation depends on traversal")
                rows = [load(line) for line in forward.splitlines()]
                result[phase] = dict(package_hash=job["package_hash"], package_sha256=file_hash(package),
                                     script_sha256=file_hash(script), rows_sha256=digest(forward),
                                     frames=[[r["frame"], r["frame_key"]] for r in rows])
        finally:
            # Client.stop never launches a daemon. This socket was absent
            # before this run and cannot name a shared-runtime daemon.
            client.stop(wait=30)
        if with_packages is not None:
            # The consumer finishes before either package leaves scratch.
            with_packages(root, result)
    return result


def cpu_keys(pair):
    need(pair["format"] == FORMAT and pair["rate"] == "30/1" and pair["window"] == [LO, HI]
         and type(pair["steps"]) is int and pair["steps"] == 1, "wrong CPU domain")
    need(all(hex64(pair[k]) for k in ("input_sha256", "ir_sha256", "daemon_id")), "tool or input")
    a, b = (pair[k] for k in PHASES)
    need(a["script_sha256"] == SOURCE and a["script_sha256"] != b["script_sha256"]
         and a["package_hash"] != b["package_hash"], "not two tangent packages")
    result = []
    for phase in (a, b):
        need(all(hex64(phase[k]) for k in ("package_hash", "package_sha256", "script_sha256", "rows_sha256")),
             "missing package identity")
        keys = []
        for i, (index, key) in zip(range(LO, HI), phase["frames"], strict=True):
            need(type(index) is int and index == i and hex64(key), "missing or reordered CPU key")
            keys.append(key)
        result.append(keys)
    return result


def device_keys(paths, cpu):
    # Optional replay against actual 'palladion keys' responses. They
    # don't themselves prove which job, file or codec profile produced bytes.
    domain, result = None, []
    by_frame, by_render = {}, {}
    for path, expected in zip(paths, cpu, strict=True):
        data = load(path.read_bytes())
        current = data["render_epoch"], data["preset_key"]
        need(all(map(hex64, current)) and domain in (None, current), "device domain")
        domain = current
        keys = []
        for i, row, key in zip(range(LO, HI), data["frames"], expected, strict=True):
            need(type(row["index"]) is int and row["index"] == i and
                 pack(row["frame"]) == pack(dict(v=1, frame=i)), "device position")
            render = row["render_key"]
            need(row["frame_key"] == key and hex64(render), "device/CPU key disagreement")
            # Within one epoch and preset the relation must be consistent
            # across BOTH packages. This does not authenticate a transcript.
            need(by_frame.setdefault(key, render) == render and by_render.setdefault(render, key) == key,
                 "inconsistent frame/render mapping")
            keys.append(render)
        result.append(keys)
    print("SUPPLIED device epoch/preset", *domain)
    return result


def boundaries(starts):
    need(isinstance(starts, list) and starts and starts[0] == LO and
         all(type(i) is int and LO <= i < HI for i in starts)
         and starts == sorted(set(starts)), "invalid absolute starts")
    return set(starts) | {HI}


def propose(before, after, starts):
    # A boundary usable only by one version cannot isolate a replacement.
    shared = sorted(boundaries(starts["before"]) & boundaries(starts["after"]))
    return [(lo, hi, "keep" if before[lo-LO:hi-LO] == after[lo-LO:hi-LO] else "repair")
            for lo, hi in zip(shared[:-1], shared[1:], strict=True)]


def audit(before, after, starts, plan):
    """Replay the actual selected source at each destination, not a dirty count."""
    allowed = [boundaries(starts[k]) for k in PHASES]
    cursor = LO
    for lo, hi, op in plan:
        need(type(lo) is int and type(hi) is int and lo == cursor and lo < hi and
             all(lo in cuts and hi in cuts for cuts in allowed), "coverage or boundary")
        need(op in ("keep", "repair"), "route")
        source = before if op == "keep" else after
        for i in range(lo, hi):
            need(source[i-LO] == after[i-LO], f"stale key at {i}")
        cursor = hi
    need(cursor == HI, "short plan")


def challenge(before, after, starts, label):
    changed = [i for i, (a, b) in enumerate(zip(before, after, strict=True), LO) if a != b]
    need(changed, "no changed key in the selected window")
    units = propose(before, after, starts)
    audit(before, after, starts, units)
    # Reconstruct the minimum repair cover independently from individual
    # mismatches. A planner that marks everything dirty is safe but useless.
    common = [i for i in starts["before"] if i in starts["after"]] + [HI]
    expected = set()
    for i in changed:
        left = max(k for k in common if k <= i)
        right = min(k for k in common if k > i)
        expected.update(range(left, right))
    actual = {i for lo, hi, op in units if op == "repair" for i in range(lo, hi)}
    need(actual == expected, "nonminimal repair cover")
    spans = []
    for lo, hi, op in units:
        if spans and spans[-1][2] == op:
            lo = spans.pop()[0]
        spans.append((lo, hi, op))
    audit(before, after, starts, spans)
    # Substitute an entire intact donor unit. All coordinates and possible
    # resets are still valid; only the ordered keys should reject the plan.
    j = next(i for i, (lo, hi, _) in enumerate(units) if lo <= changed[0] < hi)
    lo, hi, _ = units[j]
    stale = units.copy()
    stale[j] = (lo, hi, "keep")
    try:
        audit(before, after, starts, stale)
    except ValueError as e:
        need(str(e) == f"stale key at {changed[0]}", ("wrong refusal", str(e)))
    else:
        raise ValueError("stale interval accepted")
    fresh = sum(b-a for a, b, op in units if op == "repair")
    print(label, "spans", spans, "units", len(units), "conditional_keep", HI-LO-fresh,
          "conditional_repair", fresh, "REFUSED stale unit", (lo, hi), "first mismatch", changed[0])
    return units


def replay(pair, device, cuts):
    cpu = cpu_keys(pair)
    for phase, keys in zip(PHASES, cpu, strict=True):
        print(phase, "package", pair[phase]["package_hash"], "ordered CPU SHA256", digest(pack(keys)))
    before, after = device_keys(device, cpu) if device else cpu
    print("domain", "supplied render keys" if device else "CPU frame keys ONLY",
          "window", LO, HI, "steps", 1, "changed", sum(x != y for x, y in zip(before, after, strict=True)),
          "new_distinct", len(set(after)-set(before)))
    grid = list(range(LO, HI, 12))
    challenge(before, after, dict(before=grid, after=grid), "HYPOTHETICAL G12")
    # Positives alone miss a union-of-starts bug. Only the initial start
    # survives this intersection: the whole changed window must be repaired.
    offset = [LO] + list(range(LO+1, HI, 12))
    none = challenge(before, after, dict(before=grid, after=offset), "DISJOINT interior starts")
    need(none == [(LO, HI, "repair")], "used one-sided boundary")
    if cuts:
        challenge(before, after, load(cuts.read_bytes()), "SUPPLIED starts, NOT certified")
    print("PASS stale-unit control. Certified reuse 0: no verified donor/profile, reset closure,"
          " isolated or joined decode." + ("" if device else " No device keys/epoch/preset."))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    make = modes.add_parser("capture")
    make.add_argument("output", type=Path)
    make.add_argument("--build-dir", type=Path)
    check = modes.add_parser("replay")
    check.add_argument("pair", type=Path)
    check.add_argument("sha256")
    check.add_argument("--starts", type=Path)
    check.add_argument("--device", type=Path, nargs=2)
    args = parser.parse_args()
    if args.mode == "capture":
        need(not os.path.lexists(args.output), "need new pair path")
        pair = capture(args.build_dir)
        data = pack(pair)
        with args.output.open("xb") as f:
            f.write(data)
        print("PAIR_SHA256", digest(data))
        replay(pair, None, None)
    else:
        data = args.pair.read_bytes()
        need(digest(data) == args.sha256, "changed pair")
        replay(load(data), args.device, args.starts)
