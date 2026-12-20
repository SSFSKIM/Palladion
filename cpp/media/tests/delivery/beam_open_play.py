"""Fixed private launch. MID/LEFT cannot use the later 128-pose comparator."""
import os
from pathlib import Path
import sys

import beam_eight
from beam_revision import EXPORT, fingerprint, need

# Generated before the eight-only solver existed: d40229f46:sweep.counts.
CLOCK = [777932, "7b8e93e41d7893cd31c15e31532e3b7867fe722a9bc3165f26cec3ca2b79e7c1"]


def launch(mode):
    tmp = Path(os.environ["TMPDIR"])
    need(tmp.is_absolute() and tmp.resolve() != Path("/tmp") and
         EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink()
         and EXPORT.resolve().parent == tmp.resolve(), "not a private export")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    paths = [EXPORT/"MID", EXPORT/"LEFT"]
    beam_eight.verify(paths)
    comparison = tmp/"comparison"
    if mode == "eight-audit":
        # Only this consumer is linked against the dense reader.
        path = comparison/"CLOCK"
        need(fingerprint(path) == CLOCK, "different dense comparison")
        paths.append(path)
    else:
        need(mode in ("eight-quality", "eight-opening"), "unexpected playback")
        need(not os.path.lexists(comparison), "dense study already staged")
    print("eightLaunch", mode, *(p.name for p in paths), flush=True)
    os.execv(tmp/mode, [mode, *paths])


if __name__ == "__main__":
    need(len(sys.argv) == 2, "expected one playback name; no arbitrary input paths")
    launch(sys.argv[1])
