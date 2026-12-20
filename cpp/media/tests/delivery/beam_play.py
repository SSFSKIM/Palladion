"""Launch the private mixed playback with the exact files verified here."""
import os
import subprocess
import sys
from pathlib import Path

import beam_chain as chain
import beam_revision as single


def play(mode):
    window = mode in ("crop", "sheet", "openplan")
    single.need(window or mode in ("revision", "compact"), "unknown trial")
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
        chain.verify(paths, crop=window)
    if mode == "sheet":
        # A full-packet substitution and a reference have the same format.
        # Never accept a preexisting substitute or a caller-selected path.
        subs = [tmp/"SUB1", tmp/"SUB2"]
        single.need(not any(os.path.lexists(p) for p in subs), "existing substitute")
        for i, dest in enumerate(subs, 1):
            subprocess.run([tmp/"substitute", paths[i], dest], check=True,
                           stdin=subprocess.DEVNULL, timeout=60)
        for i, dest in enumerate(subs, 1):
            pin = single.fingerprint(dest)
            single.need(pin == chain.WINDOW_PINS["FRESH"+str(i)], "incorrect substitute")
            print("sheetInput", paths[i].name, dest.name, *pin)
        receiver = tmp/"sheet"
        args = [paths[0], *subs, *paths[3:]]
        extra = sum(p.stat().st_size for p in subs)
    elif mode == "openplan":
        receiver, args, extra = tmp/mode, paths, 0
    elif mode == "crop":
        receiver = tmp/"compact"
        args = [*paths, tmp/"preview"]
        extra = 0
    else:
        single.need(single.fingerprint(paths[0]) == chain.OLD and
                    single.fingerprint(paths[1]) == chain.FIRST, "first edit drift")
        receiver = tmp/mode
        args = paths
        extra = chain.OLD[0]+chain.FIRST[0]
    print("verifiedPlayback", mode, *(p.name for p in args),
          "extra_recheck_B", extra, flush=True)
    os.execv(receiver, [mode, *args])


if __name__ == "__main__":
    single.need(len(sys.argv) == 2, "expected one trial name; no path arguments")
    play(sys.argv[1])
