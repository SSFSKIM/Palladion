"""One isolated full-frame replay test, same frozen SDK pairs as holdout.py."""
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

import holdout as sdk


def run(driver):
    sdk.need(len(sys.argv) == 3 and sys.argv[1] in sdk.SHOTS, "expected SHOT FIRST")
    shot, first = sys.argv[1], int(sys.argv[2])
    sdk.need(first in sdk.SHOTS[shot][3], "not a frozen frame pair")
    sdk.need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
             os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    limit = resource.getrlimit(resource.RLIMIT_AS)[0]
    sdk.need(0 < limit <= 1 << 30, "require a soft address-space limit of at most 1 GiB")
    print("skipLimit AS_B", limit, flush=True)
    tmp = Path(os.environ["TMPDIR"])
    sdk.need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR required")
    # Reuse the unmodified build, source pins, daemon isolation and deadline
    # in this process. Its logged LEFT keys are not dense render results.
    sdk.DRIVER = sdk.BUILD / "bin" / driver
    sdk.need(all(f.is_file() for f in (sdk.DRIVER, sdk.IR, sdk.DAEMON)), "missing binaries")
    with TemporaryDirectory(prefix="sk-", dir=tmp.resolve()) as scratch:
        sdk.run(Path(scratch), shot, first)


if __name__ == "__main__":
    run("pq-skip")
