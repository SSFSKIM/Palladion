"""Single-binary experiment: does writing a frame cache pay for the next edit?

The timed process never decodes. Collect (including full decoded parity) after
the last measured job. Only trusted in-tree example scripts can be run here.
"""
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
    from . import delivery, evidence
else:
    import delivery
    import evidence

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build/release/bin"
PRESETS = {"preview": [1920, 1080], "master-1080p": [1920, 1080], "master-4k": [3840, 2160]}
# Preserve frame count and timing. Local late edit vs a change to the expression itself.
EDITS = {"vertex_form": (522, "set_value(-1.9)", "set_value(-1.5)"),
         "expr_surface": (540, "3.0 * rounded", "3.1 * rounded")}


def _scripts(name):
    _, old, new = EDITS[name]
    source = (ROOT / "examples" / name / "scene.py").read_text()
    evidence.require(source.count(old) == 1, "stale revision fixture")
    return source, source.replace(old, new)


def spec(host, scene, preset):
    case = dict(name=f"{scene}-{preset}", workload=scene, project=scene, split="development",
                suite="revision", extent=PRESETS[preset], preset=preset, steps=1, endpoint="file",
                method="wall", sink="hardware", cache="cold-then-revise", budget="engine-default",
                frames=EDITS[scene][0], rate=[60, 1], input_sha256=evidence.digest(_scripts(scene)))
    return dict(host=host, mode="same-executable", arms=["redraw", "write-cache"], cases=[case])


def _check_plan(plan):
    case, = plan["spec"]["cases"]
    original = spec(plan["spec"]["host"], case["workload"], case["preset"])
    evidence.require(evidence.digest(plan) == evidence.digest(evidence.make_plan(original)),
                     "pilot plan or source changed")
    return case


def collect(plan, directory):
    case = _check_plan(plan)
    rows = []
    reference = None
    for job in plan["jobs"]:
        folder = directory / str(job["index"])
        take = json.loads((folder / "take.json").read_text())
        identity = delivery.device((folder / "daemon.log").read_text(), first_log=(folder / "first.log").read_text())
        evidence.require(not identity["validation"], "validation active during timing")
        if rows:
            evidence.require(all(identity[k] == rows[0][k] for k in ("driver", "device")), "device changed")
        files = [delivery.verify(folder / phase) for phase in ("first", "edit")]
        first, edit = files
        # report.cache only says reads were enabled. Each written frame must also
        # have been read back from the GPU, including new frames after the edit.
        writing = first["readbacks"] > 0
        route = "write-cache" if writing else "redraw"
        evidence.require(route == job["arm"], "unexpected cache route")
        for video in files:
            evidence.require(video["device"] == identity["device"] and
                             video["cache"] is writing and
                             video["readbacks"] == (video["sources"].get("rendered", 0) if writing else 0) and
                             (writing or not video["sources"].get("cached", 0)) and
                             video["committed"] == case["frames"] and
                             all(video[k] == case[k] for k in ("preset", "extent", "rate", "sink")),
                             "unexpected output or route")
        if writing and case["workload"] == "vertex_form":
            evidence.require(edit["sources"].get("cached", 0) > 0, "late edit reused no cached frames")
        evidence.require(first["package_hash"] != edit["package_hash"] and
                         first["decoded_sha256"] != edit["decoded_sha256"], "edit did not change picture")
        signature = evidence.digest([{k: v[k] for k in ("device", "preset_key", "package_hash",
                                                         "render_epoch", "decoded_sha256")} for v in files])
        if reference is None:
            reference = signature
        evidence.require(signature == reference, "delivered picture or input changed between arms")
        take.update(identity, format=evidence.OBS, provenance="implementation", success=True,
                    actual_route=route, committed=edit["committed"], drained=edit["drained"], parity=True,
                    parity_ref=signature, files=files)
        rows.append(take)
    evidence.judge(plan, rows)
    return rows


def _pin():
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()
    evidence.require(not git("status", "--porcelain"), "run only on a clean checkout")
    with (BIN / "palladiond").open("rb") as f:
        binary = hashlib.file_digest(f, "sha256").hexdigest()
    return dict(commit=git("rev-parse", "HEAD"), binary=binary, dirty=False)


def _take(folder, job):
    # A new daemon and initially empty cache per arm, kept across the two builds.
    with tempfile.TemporaryDirectory(prefix="c11-", dir="/tmp") as tmp:
        rt = Path(tmp) / "rt"
        rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(BIN / "palladiond"), PALLADION_DAEMON_IDLE_EXIT="0")
        case = job["case"]
        scripts = _scripts(case["workload"])
        dest = Path(tmp) / "scene.py"
        shutil.copyfile(ROOT / "examples/palladion.json", Path(tmp) / "palladion.json")
        flag = {"redraw": "--no-cache", "write-cache": "--cache-write"}[job["arm"]]
        times = {}
        try:
            for phase, script in zip(("first", "edit"), scripts, strict=True):
                dest.write_text(script)
                cmd = [sys.executable, str(dest), "--encode", "--preset", case["preset"], "--sink", "hardware",
                       flag, "--out", str(folder / phase)]
                with (folder / f"{phase}.log").open("x") as log:
                    start = time.monotonic_ns()
                    proc = subprocess.run(cmd, cwd=ROOT, env=env, stdout=log, stderr=log)
                    times[phase] = time.monotonic_ns() - start
                evidence.require(proc.returncode == 0, f"scene failed at {phase}")
        finally:
            if any(rt.glob("palladiond-*.sock")):
                subprocess.run([str(BIN / "palladion"), "daemon", "stop", "--wait", "30"], check=True,
                               env=env, cwd=ROOT, capture_output=True, timeout=60)
            logs = list(rt.glob("palladiond-*.sock.log"))
            if len(logs) == 1:
                shutil.copyfile(logs[0], folder / "daemon.log")
        identity = delivery.device((folder / "daemon.log").read_text())
        evidence.require(not identity["validation"], "validation on; no timed result")
        return dict(first_ns=times["first"], wall_ns=times["edit"], actual_route=job["arm"])


def run(plan, directory, hold, max_load):
    case = _check_plan(plan)
    host = plan["spec"]["host"]
    evidence.require(host in ("mini", "palladion-l4") and (host == "mini") == (sys.platform == "darwin"),
                     "pilot runs only on its booked host")
    evidence.require(os.getenv("PALLADION_MEASURE_LOCK_FILE") and hold.strip() and 0 < max_load <= 8,
                     "requires tools/measure inside a booked, host-alone hold")
    evidence.require(not os.getenv("PYTHONDONTWRITEBYTECODE"), "warm SDK bytecode before the hold")
    evidence.require((BIN / "palladion").is_file() and (BIN / "palladiond").is_file(), "build both binaries")
    evidence.require(not directory.is_relative_to(ROOT), "keep artifacts outside the checkout")
    # Allow one uncompressed frame-cache population and the HEVC outputs.
    w, h = case["extent"]
    evidence.require(shutil.disk_usage("/tmp").free > w*h*4*case["frames"] + 5*2**30 and
                     shutil.disk_usage(directory.parent).free > 5*2**30, "insufficient space for pilot")
    if host == "mini":
        boot = subprocess.check_output(["sysctl", "-n", "kern.boottime"])
    else:
        boot = Path("/proc/sys/kernel/random/boot_id").read_bytes()
    pin = _pin()
    header = dict(pin, host=host, boot=hashlib.sha256(boot).hexdigest(), sitting=str(time.time_ns()),
                  hold=hold, alone=True, profiled=False, plan_sha256=evidence.digest(plan))
    directory.mkdir()
    old = signal.signal(signal.SIGTERM, lambda *_: sys.exit(128 + signal.SIGTERM))
    try:
        for job in plan["jobs"]:
            folder = directory / str(job["index"])
            folder.mkdir()
            load = os.getloadavg()[0]
            evidence.require(load < max_load, "pilot host busy")
            record = dict(job, **header, load=load, **_take(folder, job))
            (folder / "take.json").write_text(json.dumps(record) + "\n")
        evidence.require(pin == _pin(), "binary or checkout changed")
        (directory / "complete").write_text(header["plan_sha256"] + "\n")
    finally:
        signal.signal(signal.SIGTERM, old)
