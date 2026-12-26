"""What a hosted run keeps of its compiler store, sccache's directory (tools/lib/gate.py, "The caches").

ci_store.py merge STORE    before the gate: puts a landing's own store, restored to STORE.own, over main's in STORE, and
                           notes what each held.
ci_store.py trim STORE MB  after the gate, however it ended: drops what the next run has no use for, and answers
                           `save=true` or `save=false` in $GITHUB_OUTPUT. A landing's is then in STORE.own again, held
                           to MB.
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


def aside(store: Path) -> Path:
    return store.with_name(store.name + ".own")


def merge(store: Path, own_key: str) -> dict:
    """`own_key`: the cache that STORE.own was restored from, empty when there was none or its restore broke off."""
    if aside(store).exists() and not own_key:
        raise SystemExit("compiler store: this landing's own was restored in part; the run goes on with main's, and saves none")
    main, own = entries(store), entries(aside(store))
    for rel in own:  # its records of headers are the newer ones
        (store / rel).parent.mkdir(parents=True, exist_ok=True)
        os.replace(aside(store) / rel, store / rel)
    shutil.rmtree(aside(store), ignore_errors=True)
    return {"main": sorted(set(main) - set(own)), "own": sorted(own), "start": time.time_ns()}


def keep(files: dict[str, tuple[int, int]], state: dict, built: bool, limit: int) -> set[str]:
    """The entries a landing saves: what main's store lacks, `limit` bytes at most."""
    mains, kept = set(state["main"]), set()
    for rel, (_, stamp) in files.items():
        used = stamp > state["start"]
        if used and rel.startswith(IN_PLACE) or rel not in mains and (used or not built):
            kept.add(rel)  # a build that ended early did not come to all it would have used
    total = sum(files[rel][0] for rel in kept)
    for rel in sorted(kept, key=lambda r: files[r][1]):  # the longest unused go first
        if total <= limit:
            break
        kept.remove(rel)
        total -= files[rel][0]
    return kept


def builds_passed(summary: Path) -> bool:
    """Whether the gate's record says that every build node passed. A gate cut off by its step's limit leaves none."""
    try:
        nodes = json.loads(summary.read_text())["nodes"]
        builds = [n["status"] for n in nodes if n["job"] == "build" or n["job"].startswith("build-")]
    except (OSError, ValueError, KeyError):
        return False
    return bool(builds) and all(s == "pass" for s in builds)


def trim(store: Path, state: dict, built: bool, on_main: bool, limit: int) -> bool:
    files = {rel: f for rel, f in entries(store).items() if not os.path.basename(rel).startswith(UNWRITTEN)}
    if on_main:  # one build of one commit, and only a whole one: every run restores it
        kept = {rel for rel, (_, stamp) in files.items() if stamp > state["start"]} if built else set()
    else:
        kept = keep(files, state, built, limit)
    new = sum(files[rel][0] for rel in kept - set(state["main"]) - set(state["own"]))
    save = new >= WORTH_BYTES
    print(f"compiler store: the builds {'passed' if built else 'did not all pass'}; {len(kept)} of {len(files)} entries, "
          f"{sum(files[r][0] for r in kept) / 1e6:.0f} of {sum(s for s, _ in files.values()) / 1e6:.0f} MB, are this "
          f"run's to keep, {new / 1e6:.1f} MB of it new: {'saved' if save else 'not saved'}")
    if save:
        for rel in set(entries(store)) - kept:
            (store / rel).unlink(missing_ok=True)
        if not on_main:
            store.rename(aside(store))
    return save


def main(argv: list[str]) -> int:
    command, store = argv[0], Path(argv[1]).expanduser()
    temp = Path(os.environ["RUNNER_TEMP"])
    note = temp / "compiler-store.json"
    if command == "merge":
        note.write_text(json.dumps(merge(store, os.environ["OWN_KEY"])))
        return 0
    if command == "trim":
        save = trim(store, json.loads(note.read_text()), builds_passed(temp / "gate/summary.json"),
                    os.environ["GITHUB_REF"] == "refs/heads/main", int(argv[2]) * 1_000_000)
        with open(os.environ["GITHUB_OUTPUT"], "a") as f:
            f.write(f"save={'true' if save else 'false'}\n")
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
