"""tools/lib/on.py's process scan (`procs_under`): on Linux one `find` selects the processes whose
working directory is in the root, and only those are read. The lines it prints are the ones the
scan that read every process printed (REFERENCE below, kept as it was), over the same processes,
with a root that has glob characters and spaces in it and a sibling that shares its prefix.
macOS is not covered here, and need not be: it has no /proc, so procs_under takes its lsof half
there, which the selection step does not touch (test_on.py and test_gate_hosts.py exercise it)."""

import os
import subprocess
import sys
import time
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "lib"))
import on  # noqa: E402

# The Linux half of procs_under before the selection step, verbatim: every process read.
REFERENCE = " ".join(line.strip() for line in r"""
procs_under() { local root=$1 p c n r t;
    for p in /proc/[0-9]*; do c=$(readlink "$p/cwd" 2>/dev/null) || continue;
      case "$c/" in "$root"/*)
        n=$(tr '\0' '\n' < "$p/cmdline" 2>/dev/null | head -n 1); n=${n##*/};
        [ -n "$n" ] || { n=$(readlink "$p/exe" 2>/dev/null); n=${n%% (deleted)}; n=${n##*/}; };
        [ -n "$n" ] || n=$(cat "$p/comm" 2>/dev/null); n=${n//[$'\t\r']/ };
        r=$(tr '\0' '\n' < "$p/environ" 2>/dev/null | sed -n 's/^PALLADION_GATE_RUN_ID=//p' | head -n 1);
        printf 'proc\t%s\t%s\t%s\t%s\t\n' "${p#/proc/}" "$n" "$c" "${r//[$'\t\r']/ }";;
      esac;
    done;
  echo scan-ok; }
""".strip().splitlines()) + "\n"

pytestmark = pytest.mark.skipif(not Path("/proc/self").is_dir(), reason="the selection step is Linux's (/proc)")


def scan(script: str, root: Path, env: dict | None = None) -> list[str]:
    # under pipefail, as a caller's script may be: a check that relied on a pipe would misread it
    r = subprocess.run(["bash", "-o", "pipefail", "-c", script + 'procs_under "$1"', "-", str(root)],
                       capture_output=True, text=True, check=True, env=env)
    return sorted(r.stdout.split("\n")[:-1])


@pytest.mark.parametrize("name", ["wt [a]*? b", "wt\n"])  # glob characters and a space; a trailing newline
def test_the_selected_scan_prints_what_reading_every_process_printed(tmp_path, name):
    base = tmp_path / "c1"
    root = base / name  # find's -lname must not read the name as a pattern, nor lose its newline
    places = [root, root / "sub", base / f"{name}-other", base / "wt xa? b", tmp_path]
    for p in places:
        p.mkdir(parents=True, exist_ok=True)
    gone = root / "gone"
    gone.mkdir()
    procs = [subprocess.Popen(["sleep", "60"], cwd=p, env={**os.environ, "PALLADION_GATE_RUN_ID": f"run-{i}"})
             for i, p in enumerate(places)]
    procs.append(subprocess.Popen(["sleep", "60"], cwd=gone))
    try:
        gone.rmdir()  # a working directory removed under its process: "(deleted)" in the link
        time.sleep(0.2)
        new, old = scan(on.PROCS_SH, root), scan(REFERENCE, root)
        assert new == old
        # a find that cannot select (no -lname, say) is not taken for "nothing works here": every
        # process is read, as before
        stub = tmp_path / "bin"
        stub.mkdir(exist_ok=True)
        for body in ("echo \"find: unknown predicate '-lname'\" >&2; exit 1",  # it cannot select
                     "exit 1",  # it failed and said nothing
                     "kill -9 $$",  # it was killed
                     "echo \"find: '/proc/1': Permission denied\" >&2; exit 1",  # a pid it may not list
                     # a complaint it should not have, a long result, then a benign one: a check by
                     # pipes would stop reading early and, under pipefail, misread that as clean
                     "echo 'find: something else' >&2; yes /proc/0/cwd | head -n 200000; "
                     "echo \"find: '/proc/1/cwd': Permission denied\" >&2; exit 1"):
            (stub / "find").write_text(f"#!/bin/sh\n{body}\n")
            (stub / "find").chmod(0o755)
            assert scan(on.PROCS_SH, root, {**os.environ, "PATH": f"{stub}:{os.environ['PATH']}"}) == old, body
        found = {x.split("\t")[1] for x in new if x.startswith("proc\t")}
        # both read a working directory with $(readlink), which drops a trailing newline, so a
        # process in such a root itself is missed by both alike; those inside it are found
        inside = (procs[1], procs[5]) if name.endswith("\n") else (procs[0], procs[1], procs[5])
        assert found == {str(p.pid) for p in inside}, new
        assert new[-1] == "scan-ok"
    finally:
        for p in procs:
            p.kill()
            p.wait()
