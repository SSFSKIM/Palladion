"""Launch the private mixed playback with the exact files verified here."""
import os
import sys
from pathlib import Path

import beam_chain as chain
import beam_revision as single


def play(mode):
    single.need(mode in ("revision", "compact"), "unknown trial")
    export = single.EXPORT
    single.need(export.is_absolute() and export.is_dir() and not export.is_symlink()
                and export.resolve() != Path("/tmp"), "private export required")
    single.need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1
                and os.getpriority(os.PRIO_PROCESS, 0) >= 18, "single CPU at nice 18 required")
    tmp = Path(os.environ["TMPDIR"])
    single.need(tmp.is_absolute() and tmp.resolve() == export.resolve().parent
                and tmp.resolve() != Path("/tmp"), "unexpected private runtime")
    if mode == "revision":
        single.verify()
        paths = [export/name for name in single.FILES]
    else:
        paths = [export/name for name in chain.FILES]
        chain.verify(paths)
    # This motion and grid have a known cold and first patch even when
    # the producer takes the selected-lane route. No arbitrary receiver
    # arguments, donor substitution, or independent reordering.
    single.need(single.fingerprint(paths[0]) == chain.OLD and
                single.fingerprint(paths[1]) == chain.FIRST, "first edit drift")
    print("verifiedPlayback", mode, *(p.name for p in paths),
          "first_pair_recheck_B", chain.OLD[0]+chain.FIRST[0], flush=True)
    os.execv(tmp/mode, [mode, *paths])


if __name__ == "__main__":
    single.need(len(sys.argv) == 2, "expected revision or compact; no path arguments")
    play(sys.argv[1])
