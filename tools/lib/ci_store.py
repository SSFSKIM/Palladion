"""What a hosted run keeps of its compiler store, sccache's directory (tools/lib/gate.py, "The caches").

ci_store.py merge STORE   before the gate: puts this pull request's own store, which the workflow set aside in
                          STORE.own, over main's in STORE, and notes what each held. On main there is only main's.
ci_store.py trim STORE    after the gate, however it ended: drops what the next run has no use for, and answers
                          `save=true` or `save=false` in $GITHUB_OUTPUT.
"""

from __future__ import annotations

import json
import os
import shutil
import sys
import time
from pathlib import Path

# A run that compiled less than this (a dozen objects) saves nothing: its successor compiles that much again, and the
# store already kept stays the newest, where a copy of it would push another store out of the repository's room.
WORTH_BYTES = 4_000_000
# After a build that did not pass, the store is held to this many times main's: a landing that fails again and again
# would otherwise save every version it compiled.
UNFINISHED_ROOM = 1.25
# sccache's records of which headers a source read. They change in place, unlike every other entry, whose name is the
# hash of what it was compiled from.
IN_PLACE = "preprocessor/"
UNWRITTEN = ".sccachetmp"  # an entry sccache was still writing when it was stopped


def entries(store: Path) -> dict[str, tuple[int, int]]:
    """Each file under `store`: its size and its time in ns, which sccache sets when it writes an entry and when it reads it."""
    out = {}
    for d, _, files in os.walk(store):
        for f in files:
            try:
                st = os.stat(os.path.join(d, f))
            except FileNotFoundError:  # a server told to stop is still finishing an entry
                continue
            out[os.path.relpath(os.path.join(d, f), store)] = (st.st_size, st.st_mtime_ns)
    return out


def merge(store: Path, on_main: bool) -> dict:
    aside = store.with_name(store.name + ".own")
    main, own = entries(store), entries(aside)
    for rel in own:  # its records of headers are the newer ones
        (store / rel).parent.mkdir(parents=True, exist_ok=True)
        os.replace(aside / rel, store / rel)
    shutil.rmtree(aside, ignore_errors=True)
    return {"own": sorted(main if on_main else own), "mains": [] if on_main else sorted(set(main) - set(own)),
            "main_bytes": sum(size for size, _ in main.values()), "start": time.time_ns()}


def keep(files: dict[str, tuple[int, int]], state: dict, built: bool) -> tuple[set[str], int]:
    """The entries to save, and how many of their bytes this run compiled."""
    own, mains = set(state["own"]), set(state["mains"])
    kept = set()
    for rel, (_, stamp) in files.items():
        used = stamp > state["start"]
        if os.path.basename(rel).startswith(UNWRITTEN):
            continue
        if rel in mains:  # the next run restores main's store too
            if used and rel.startswith(IN_PLACE):
                kept.add(rel)
        elif used or not built:  # a build that ended early did not come to all it would have used
            kept.add(rel)
    if not built and state["main_bytes"]:
        total = sum(files[rel][0] for rel in kept)
        for rel in sorted(kept, key=lambda r: files[r][1]):  # the longest unused first
            if total <= UNFINISHED_ROOM * state["main_bytes"]:
                break
            kept.remove(rel)
            total -= files[rel][0]
    return kept, sum(files[rel][0] for rel in kept if rel not in own and rel not in mains)


def builds_passed(summary: Path) -> bool:
    """Whether the gate's record says that every build node passed. A gate cut off by its step's limit leaves none."""
    try:
        nodes = json.loads(summary.read_text())["nodes"]
        builds = [n["status"] for n in nodes if n["job"] == "build" or n["job"].startswith("build-")]
    except (OSError, ValueError, KeyError):
        return False
    return bool(builds) and all(s == "pass" for s in builds)


def trim(store: Path, state: dict, built: bool) -> bool:
    files = entries(store)
    kept, new = keep(files, state, built)
    for rel in set(files) - kept:
        (store / rel).unlink(missing_ok=True)
    save = new >= WORTH_BYTES
    print(f"compiler store: the builds {'passed' if built else 'did not all pass'}; {len(kept)} of {len(files)} entries, "
          f"{sum(files[r][0] for r in kept) / 1e6:.0f} of {sum(s for s, _ in files.values()) / 1e6:.0f} MB, are this "
          f"run's to keep, {new / 1e6:.1f} MB of it new: {'saved' if save else 'not saved'}")
    return save


def main(argv: list[str]) -> int:
    command, store = argv[0], Path(argv[1]).expanduser()
    temp = Path(os.environ["RUNNER_TEMP"])
    note = temp / "compiler-store.json"
    if command == "merge":
        note.write_text(json.dumps(merge(store, os.environ["GITHUB_REF"] == "refs/heads/main")))
        return 0
    if command == "trim":
        save = trim(store, json.loads(note.read_text()), builds_passed(temp / "gate/summary.json"))
        with open(os.environ["GITHUB_OUTPUT"], "a") as f:
            f.write(f"save={'true' if save else 'false'}\n")
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
