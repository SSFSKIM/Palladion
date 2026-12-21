"""Single-binary experiment: does writing a frame cache pay for the next edit?

Paired takes defer decoding. A separate single-file probe after all pairs
includes verification. Only trusted in-tree library scripts can be run here.
"""
from functools import cache
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import time

if __package__:
    from . import cue, delivery, evidence, executor, stages, store_pair, suite
else:
    import cue
    import delivery
    import evidence
    import executor
    import stages
    import store_pair
    import suite

ROOT = suite.ROOT
BIN = suite.BIN
PRESETS = {"preview": [1920, 1080], "master-1080p": [1920, 1080], "master-4k": [3840, 2160]}
EDITS = (*suite.SHOTS, *suite.NATIVE_CUTS, "unroll")


def _shot(scene):
    catalog = suite.catalog(["circle_area" if scene == "unroll" else scene])
    evidence.require(not catalog["gaps"], f"missing or stale shot: {scene}")
    shot = catalog["shots"][0]
    if scene == "unroll":
        # This alternate script uses the original's lock and SCRIPT path.
        # Keep both in the staging manifest without adding a new origin.
        script = Path(shot["script"]).with_name("unroll.py")
        inputs = {**shot["inputs"], str(script): hashlib.sha256((suite.ROOT/script).read_bytes()).hexdigest()}
        shot.update(name=scene, script=str(script), inputs=inputs, input_sha256=evidence.digest(inputs),
                    edit="cue", edit_args=["--late"], edit_sha256=evidence.digest([inputs, [], ["--late"]]),
                    features=["locked-narration", "word-cue", "expression-paths"])
    return shot


def _phase_args(shot, dest, phase):
    if phase == "first":
        return []
    if "edit_args" in shot:
        return shot["edit_args"]
    suite.edit(shot, dest)
    return []


def spec(host, scene, preset, *, verified=False, height=None, isolate_cache=False):
    return _shot_spec(host, _shot(scene), preset, verified=verified, height=height, isolate_cache=isolate_cache)


def _shot_spec(host, shot, preset, *, verified=False, height=None, isolate_cache=False):
    scene = shot["name"]
    if height is None:
        height = PRESETS[preset][1]
    evidence.require(preset in PRESETS and type(height) is int and height in suite.HEIGHTS, "bad shot settings")
    case = dict(name=f"{scene}-{preset}-{height}h", workload=scene, project=shot["project"], split=shot["split"],
                family=shot["family"], asset_family=shot["asset_family"], edit=shot["edit"],
                suite="revision", extent=[height*16//9, height], preset=preset, steps=1, endpoint="file",
                method="wall", sink="hardware", cache="cold-then-revise", budget="engine-default",
                frames=shot["frames"], rate=[shot["fps"], 1], input_sha256=shot["edit_sha256"])
    if scene == "unroll":
        evidence.require(not isolate_cache, "the cue retime already has a seeded control")
        if verified:
            case["verified_original"] = True
        # Charge the original write even when no new picture is needed.
        # Zero edit readbacks cannot establish an active write policy.
        return dict(host=host, mode="same-executable", cases=[case],
                    arms=["redraw", "seed-redraw", "seed-read"],
                    extra_pairs=[["seed-redraw", "seed-read"]])
    if isolate_cache:
        evidence.require(not verified, "seeded comparison has no direct original")
        case["isolate_cache"] = True
        return dict(host=host, mode="same-executable", cases=[case],
                    arms=["seed-redraw", "seed-read", "write-cache"],
                    extra_pairs=[["seed-read", "write-cache"]])
    if verified:
        case["verified_original"] = True
    return dict(host=host, mode="same-executable", arms=["redraw", "write-cache"], cases=[case])


def store_spec(host):
    evidence.require(host == "palladion-l4-spot2", "store trial needs its named standby")
    result = spec(host, "cube_shell", "master-1080p", verified=True, height=2160)
    result["cases"][0]["store_pair"] = True
    result.update(arms=["redraw", *store_pair.WRITERS], extra_pairs=[list(store_pair.WRITERS)])
    return result


def _check_plan(plan):
    case, = plan["spec"]["cases"]
    if case.get("store_pair"):
        original = store_spec(plan["spec"]["host"])
    else:
        original = spec(plan["spec"]["host"], case["workload"], case["preset"],
                        verified=case.get("verified_original", False), height=case["extent"][1],
                        isolate_cache=case.get("isolate_cache", False))
    evidence.require(evidence.digest(plan) == evidence.digest(evidence.make_plan(original)),
                     "pilot plan or source changed")
    return case


def revision_work(first, edit):
    """Count prior-file hits only at first use of each key in the edit."""
    original = []
    prior = set()
    for key, source in first:
        evidence.require(source == "rendered" or key in prior, "original key not rendered on first use")
        prior.add(key)
        original.append(key)
    seen = set()
    hits = 0
    changed = 0
    for old, (key, source) in zip(original, edit, strict=True):
        changed += old != key
        if key not in seen and source == "cached":
            evidence.require(key in prior, "cache hit from outside this take")
            hits += 1
        seen.add(key)
    return dict(changed_positions=changed, prior_keys=len(seen & prior), prior_cache_hits=hits)


def _check_retime(video, work):
    evidence.require(work["changed_positions"] > 0 and not video["sources"].get("rendered", 0)
                     and work["prior_cache_hits"] == work["prior_keys"] == video["distinct_keys"] > 0,
                     "expected a moved sequence with no new draws")


def _jobs(plan, validate):
    # The first unmirrored block exercises every policy once.
    return plan["jobs"][:len(plan["spec"]["arms"])] if validate else plan["jobs"]


def _policy(video):
    # The report's cache bit is read permission, not evidence of writes.
    evidence.require(type(video["cache"]) is bool, "missing cache permission")
    rendered = video["sources"].get("rendered", 0)
    if not video["cache"]:
        evidence.require(not video["sources"].get("cached", 0) and not video["readbacks"],
                         "cache activity on redraw")
        return "off"
    if not video["readbacks"]:
        return "read"
    evidence.require(video["readbacks"] == rendered, "partial readback")
    return "write"


POLICIES = {"redraw": ("off", "off"), "write-cache": ("write", "write"),
            "sync-store": ("write", "write"), "async-store": ("write", "write"),
            "seed-redraw": ("write", "off"), "seed-read": ("write", "read")}
FLAGS = {"off": ["--no-cache"], "write": ["--cache-write"], "read": []}


def collect(plan, directory, *, validate=False):
    case = _check_plan(plan)
    rows = []
    reference = None
    decodes = {}
    for job in _jobs(plan, validate):
        folder = directory / str(job["index"])
        take = json.loads((folder / "take.json").read_text())
        identity = delivery.device((folder / "daemon.log").read_text(), first_log=(folder / "first.log").read_text())
        expected = ("api+shader" if plan["spec"]["host"] == "mini" else "on") if validate else "off"
        evidence.require(identity["validation_level"] == expected, "wrong validation state")
        if rows:
            evidence.require(all(identity[k] == rows[0][k] for k in ("driver", "device")), "device changed")
        files = []
        for phase in ("first", "edit"):
            (directory / "checking.json").write_text(json.dumps(
                dict(index=job["index"], arm=job["arm"], phase=phase)))
            files.append(delivery.verify(folder / phase, decodes=decodes))
            if not validate:
                report = json.loads((folder / phase / "report.json").read_text())
                take.setdefault("file_stages", {})[phase] = stages.capture(report)
        first, edit = files
        route = job["arm"]
        observed = _policy(first), _policy(edit)
        evidence.require(observed == POLICIES[route], "unexpected cache route")
        for video in files:
            evidence.require(video["device"] == identity["device"] and
                             video["committed"] == case["frames"] and
                             all(video[k] == case[k] for k in ("preset", "extent", "rate", "sink")),
                             "unexpected output or route")
        timelines = [video.pop("timeline") for video in files]
        work = revision_work(*timelines)
        streams = [[key for key, _ in timeline] for timeline in timelines]
        if case["workload"] == "unroll":
            cue.check_pair(files, streams, case["input_sha256"])
            if route == "seed-read":
                _check_retime(edit, work)
        for video, keys in zip(files, streams, strict=True):
            video["keys_sha256"] = evidence.digest(keys)
        if case.get("store_pair"):
            take["store_stats"] = store_pair.check_take(folder, route, files, work, validate)
        if case.get("isolate_cache") and edit["cache"]:
            evidence.require(work["prior_keys"] > 0 and work["prior_cache_hits"] == work["prior_keys"],
                             "seeded comparison needs every shared key to hit")
        if edit["cache"] and case["workload"] == "vertex_form":
            evidence.require(0 < work["prior_cache_hits"] <= edit["sources"].get("cached", 0),
                             "late edit reused no original frames")
        evidence.require(first["package_hash"] != edit["package_hash"] and
                         first["decoded_sha256"] != edit["decoded_sha256"], "edit did not change picture")
        signature = evidence.digest([{k: v[k] for k in ("device", "preset_key", "package_hash",
                                                         "render_epoch", "decoded_sha256", "keys_sha256")} for v in files])
        if reference is None:
            reference = signature
        evidence.require(signature == reference, "delivered picture or input changed between arms")
        take.update(identity, format=evidence.OBS, provenance="implementation", success=True,
                    actual_route=route, committed=edit["committed"], drained=edit["drained"], parity=True,
                    parity_ref=signature, files=files, revision_work=work)
        rows.append(take)
    if not validate:
        if case.get("verified_original"):
            (directory / "checking.json").write_text(json.dumps(dict(arm="redraw", phase="verified-original")))
            rows[0]["verified_original"] = json.loads((directory/"ready/receipt.json").read_text())
            # Isolation remains unconfirmed until the operator checks the gate.
            evidence._direct_encode([r for r in rows if r["arm"] == "redraw"])
        evidence.judge(plan, rows)
    return rows


def _take(folder, job, base_env, validate, *, ready=False):
    evidence.require(not ready or (not validate and job["arm"] == "redraw"), "wrong verification probe")
    # A new daemon and initially empty cache per arm, kept across the two builds.
    with tempfile.TemporaryDirectory(prefix="c11-", dir="/tmp") as tmp:
        rt = Path(tmp) / "rt"
        rt.mkdir(mode=0o700)
        env = dict(base_env, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(BIN / "palladiond"), PALLADION_DAEMON_IDLE_EXIT="0")
        case = job["case"]
        if case.get("store_pair"):
            env["PALLADION_C11_STORE"] = job["arm"]
        shot = _shot(case["workload"])
        evidence.require(shot["edit_sha256"] == case["input_sha256"], "shot changed during sitting")
        dest = suite.stage(shot, Path(tmp))
        width, height = case["extent"]
        times = {}
        try:
            for phase, policy in zip(("first", "edit"), POLICIES[job["arm"]], strict=True):
                args = _phase_args(shot, dest, phase)
                cmd = [sys.executable, str(dest), *args, "--encode", "--preset", case["preset"], "--sink", "hardware",
                       "--size", f"{width}x{height}", *FLAGS[policy], "--out", str(folder / phase)]
                with (folder / f"{phase}.log").open("x") as log:
                    if not validate:
                        start = time.monotonic_ns()
                    proc = subprocess.run(cmd, cwd=ROOT, env=env, stdout=log, stderr=log)
                    if not validate:
                        times[phase] = time.monotonic_ns() - start
                evidence.require(proc.returncode == 0, f"scene failed at {phase}")
                if ready:
                    try:
                        video = delivery.verify(folder / phase)
                    except Exception:
                        (folder/"verification-failed").touch()
                        raise
                    verified_ns = time.monotonic_ns() - start
                    video["keys_sha256"] = evidence.digest([k for k, _ in video.pop("timeline")])
                    break
            if validate and job["arm"] in store_pair.WRITERS:
                times["cache_replay"] = store_pair.replay(folder, env)
        finally:
            executor.stop_private(BIN / "palladion", env)
            logs = list(rt.glob("palladiond-*.sock.log"))
            if len(logs) == 1:
                shutil.copyfile(logs[0], folder / "daemon.log")
        identity = delivery.device((folder / "daemon.log").read_text(), first_log=(folder/"first.log").read_text())
        evidence.require(identity["validation"] is validate, "wrong validation state")
        if ready:
            report = json.loads((folder/"first/report.json").read_text())
            build, enc = report["jobs"][0], report["jobs"][-1]
            stages = dict(builder_s=report["builder_seconds"], build_job_s=build["job_seconds"],
                          build_stages_s=build["stages"], package_write_s=build["write_seconds"],
                          encode_job_s=enc["job_seconds"], frame_bytes_read_on_cpu=enc["frame_bytes_read_on_cpu"],
                          host_barriers=enc["host_barriers"])
            return dict(identity, file_ns=times["first"], verified_ns=verified_ns, video=video, stages=stages)
        return times if validate else dict(first_ns=times["first"], wall_ns=times["edit"])


class CpuSampleError(ValueError):
    """No valid interval to judge; no render was attempted."""


class HostLoad(ValueError):
    """The host did not meet the load limit before launching a take."""


def _load_below(limit, *, settle=False):
    # Only the initial sample can carry the gate's build. Do not pause between
    # takes to select favorable conditions or give one arm more cooling time.
    load = os.getloadavg()[0]
    if settle and load >= limit:
        print(f"C11: waiting up to 180 s for load {load:.2f} to fall below {limit}", flush=True)
        deadline = time.monotonic() + 180
        while load >= limit:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            time.sleep(min(5, remaining))
            load = os.getloadavg()[0]
    if not load < limit:
        raise HostLoad(f"pilot host busy: load {load:.2f}, need < {limit}")
    return load


def _cpu_ticks():
    lines = Path("/proc/stat").read_text().splitlines()
    # user nice system idle iowait irq softirq steal. Guest is already
    # included in user/nice; count only idle as available.
    fields = lines[0].split()
    cpus = [line.split()[0] for line in lines[1:] if line.startswith("cpu")]
    evidence.require(fields[0] == "cpu" and len(fields) >= 9 and cpus, "missing CPU counters")
    return cpus, list(map(int, fields[1:9]))


@cache
def _mach_host():
    # Retain a single port right for the life of this pilot process.
    import ctypes as c

    lib = c.CDLL(None)
    lib.mach_host_self.restype = c.c_uint
    lib.host_statistics.argtypes = (c.c_uint, c.c_int, c.POINTER(c.c_uint), c.POINTER(c.c_uint))
    return lib.host_statistics, lib.mach_host_self()


def _mach_ticks():
    import ctypes as c

    statistics, port = _mach_host()
    # mach/host_info.h HOST_CPU_LOAD_INFO = 3. mach/machine.h:
    # user, system, idle, nice. Fail closed on a wrap or stale sample.
    ticks = (c.c_uint * 4)()
    count = c.c_uint(len(ticks))
    cpus = os.cpu_count()
    status = statistics(port, 3, ticks, c.byref(count))
    evidence.require(status == 0 and count.value == len(ticks) and cpus, "missing Mach CPU counters")
    return range(cpus), list(ticks)


def _quiet_sample(host, limit, *, first):
    read, idle = (_mach_ticks, 2) if host == "mini" else (_cpu_ticks, 3)
    # The minute average between takes includes our own renders. Measure
    # current capacity with the same fixed gap on both arms, never a retry.
    load = _load_below(limit, settle=True) if first else os.getloadavg()[0]
    try:
        cpus, start = read()
        time.sleep(1)
        after, end = read()
        delta = [b-a for a, b in zip(start, end, strict=True)]
        total = sum(delta)
        evidence.require(cpus == after and min(delta) >= 0 and total > 0, "invalid CPU counter delta")
    except (ValueError, OSError, IndexError, AttributeError) as exc:
        raise CpuSampleError("could not measure current CPU use") from exc
    busy = len(cpus)*(total-delta[idle])/total
    if busy >= limit:
        raise HostLoad(f"pilot host busy: {busy:.2f} CPUs, need < {limit}")
    return dict(load=load, busy_cpus=busy, cpu_count=len(cpus), cpu_ticks=delta)


def run(plan, directory, hold, max_load, *, validate=False):
    case = _check_plan(plan)
    host = plan["spec"]["host"]
    evidence.require(host in executor.pilot_hosts() and (host == "mini") == (sys.platform == "darwin"),
                     "pilot runs only on its booked host")
    base_env = executor.launch(os.environ, host, hold, validate=validate)
    evidence.require(0 < max_load <= 8, "bad load threshold")
    pin = executor.pin(ROOT)
    executor.warm_python(ROOT, base_env)
    evidence.require(not directory.is_relative_to(ROOT), "keep artifacts outside the checkout")
    # Both populations can coexist until this take finishes.
    w, h = case["extent"]
    evidence.require(shutil.disk_usage("/tmp").free > 2*w*h*4*case["frames"] + 5*2**30 and
                     shutil.disk_usage(directory.parent).free > 5*2**30, "insufficient space for pilot")
    if host == "mini":
        boot = subprocess.check_output(["sysctl", "-n", "kern.boottime"])
    else:
        boot = Path("/proc/sys/kernel/random/boot_id").read_bytes()
    header = dict(pin, host=host, boot=hashlib.sha256(boot).hexdigest(), sitting=str(time.time_ns()),
                  hold=hold, alone=False, profiled=False, plan_sha256=evidence.digest(plan))
    directory.mkdir()
    old = signal.signal(signal.SIGTERM, lambda *_: sys.exit(128 + signal.SIGTERM))
    try:
        for job in _jobs(plan, validate):
            folder = directory / str(job["index"])
            folder.mkdir()
            sample = _quiet_sample(host, max_load, first=job["index"] == 0)
            before = executor.marker(host)
            times = _take(folder, job, base_env, validate)
            record = dict(job, **header, **sample, before=before, after=executor.marker(host), **times)
            (folder / "take.json").write_text(json.dumps(record) + "\n")
        if not validate and case.get("verified_original"):
            folder = directory / "ready"
            folder.mkdir()
            sample = _quiet_sample(host, max_load, first=False)
            before = executor.marker(host)
            receipt = _take(folder, plan["jobs"][0], base_env, False, ready=True)
            receipt.update(**sample, before=before, after=executor.marker(host))
            (folder/"receipt.json").write_text(json.dumps(receipt) + "\n")
        evidence.require(pin == executor.pin(ROOT), "binary or checkout changed")
        (directory / "complete").write_text(header["plan_sha256"] + "\n")
    finally:
        signal.signal(signal.SIGTERM, old)
