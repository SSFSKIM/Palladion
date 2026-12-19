"""Gate-owned measurement provenance. A live reservation is not a clean measurement."""
import hashlib
import os
import re
import select
import subprocess
import sys
import tomllib
from pathlib import Path

if __package__:
    from .evidence import require
else:
    from evidence import require


HOSTS_FILE = Path(__file__).resolve().parents[2] / "ci/hosts.toml"
PRIMARY = ("mini", "palladion-l4")


def pilot_hosts():
    # Only an explicitly named standby may take a timed node. The gate's
    # other untimed alternatives are not eligible.
    with HOSTS_FILE.open("rb") as stream:
        role = tomllib.load(stream)["host"]["l4"]
    return (*PRIMARY, *role.get("standby", []))


def check_boot(row, validated):
    # A preemptible machine can return on a different physical GPU with the
    # same public name, disk and driver. A fresh boot needs a fresh check.
    if row["host"] not in PRIMARY:
        require(re.fullmatch(r"[0-9a-f]{64}", row["boot"]) and row["boot"] == validated.get("boot"),
                "standby boot changed or not validated")


def pin(root):
    # Same marker as gate.head_and_dirty. A gate *hold* synchronizes a worktree,
    # so only a clean, exact-commit gate run is suitable for this producer.
    commit = (root / ".pld-sync-commit").read_text().strip()
    require(re.fullmatch(r"[0-9a-f]{40}", commit), "need an exact commit sync")
    with (root / "build/release/bin/palladiond").open("rb") as f:
        binary = hashlib.file_digest(f, "sha256").hexdigest()
    return dict(commit=commit, binary=binary, dirty=False)


def launch(env, host, hold, *, validate=False):
    require(host in pilot_hosts() and host == env.get("PALLADION_GATE_MACHINE") and
            hold and hold == env.get("PALLADION_GATE_RUN_ID"), "wrong gate machine or run")
    name = "c11-revision-check" if validate else "c11-revision-time"
    require(name == env.get("PALLADION_GATE_JOB") and (validate or env.get("PALLADION_MEASURE_LOCK_FILE")),
            "requires a named gate job; time under tools/measure")
    clean = {k: v for k, v in env.items() if not k.startswith(("VK_", "MTL_", "PALLADION_GPU_", "GTEST_"))}
    if validate:
        if host == "mini":
            clean.update(MTL_DEBUG_LAYER="1", MTL_SHADER_VALIDATION="1")
        else:
            clean.update(PALLADION_GPU_VALIDATION="1")
            for k in ("VK_LAYER_PATH", "VK_ADD_LAYER_PATH"):
                if k in env:
                    clean[k] = env[k]
    else:
        clean.update(VK_LOADER_LAYERS_DISABLE="~implicit~")
    return clean


def check_gate(gate, job, host, commit, run_id):
    """A producer may write its output before the gate can record the node's final state."""
    require(gate["dirty"] is False and gate["changed_during_run"] is False and not gate["gate_errors"]
            and host not in gate.get("lost", {}), "gate not clean or machine lost")
    node, = (x for x in gate["nodes"] if x["job"] == job and x["machine"] == host)
    require(node["status"] == "pass" and run_id and run_id == gate["run_id"] and commit == gate["commit"],
            "gate does not match producer")


def attest(rows, gate, quiet_run):
    """Only the operator can attest exclusivity after inspecting the booking and logs."""
    require(quiet_run and rows, "missing isolation attestation")
    host = rows[0]["host"]
    check_gate(gate, "c11-revision-time", host, rows[0]["commit"], quiet_run)
    require(all(r["host"] == host and r["hold"] == quiet_run
            and r["commit"] == gate["commit"] for r in rows), "gate does not match takes")
    for row in rows:
        row.update(alone=True, quiet_run=quiet_run)


def warm_python(root, env):
    require(not env.get("PYTHONDONTWRITEBYTECODE") and env.get("PYTHONPYCACHEPREFIX"),
            "need a gate run's bytecode directory")
    subprocess.run([sys.executable, "-m", "compileall", "-q", str(root / "python/palladion"),
                    str(root / "python/palladion_materializer/src")], env=env, check=True)
    subprocess.run([sys.executable, "-c", "import numpy, palladion, palladion.runner"], env=env, check=True)


def stop_private(cli, env):
    """On Linux, wait for the actual private process before taking the last isolation sample."""
    rt = Path(env["PALLADION_RUNTIME_DIR"])
    sockets = list(rt.glob("palladiond-*.sock"))
    if not sockets:
        return
    pidfd = None
    try:
        try:
            if sys.platform == "linux":
                # Shutdown acknowledges EOF before device destruction. Bind the
                # handle while our own socket and daemon are still live.
                sock, = sockets
                log = Path(str(sock)+".log").read_text(errors="replace")
                pid, = re.findall(r"palladiond\[(\d+)\]: serving build [0-9a-f]{64} at "
                                  + re.escape(str(sock)) + r", idle exit ", log)
                pidfd = os.pidfd_open(int(pid))
        finally:
            subprocess.run([cli, "daemon", "stop", "--wait", "30"], env=env,
                           capture_output=True, check=True, timeout=60)
        if pidfd is not None:
            poll = select.poll()
            poll.register(pidfd, select.POLLIN)
            require(any(mask & select.POLLIN for _, mask in poll.poll(30_000)),
                    "private daemon did not exit")
    finally:
        if pidfd is not None:
            os.close(pidfd)


def marker(host):
    """A take's edge refuses competition (mark.sh --edge, exit 76), never utilization: load left
    between takes is the sitting's own, and pausing or a threshold here would bias the next take."""
    if host == "mini":
        processes = subprocess.check_output(["ps", "-axo", "comm="], text=True)
        require(not re.search(r"Runner\.Worker|Virtualization\.VirtualMachine|(?:^|/)(tart|lume|anka|qemu-system[^/]*)$",
                              processes, flags=re.MULTILINE), "busy: CI worker or VM")
    line = subprocess.check_output([str(Path(__file__).resolve().parents[1] / "tools/mark.sh"), "--edge"], text=True).strip()
    if host != "mini":
        require(line.endswith(" apps none") and "gpu ?" not in line, "GPU busy or cannot read users")
    return line
