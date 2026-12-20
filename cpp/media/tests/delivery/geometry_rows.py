"""Private CPU proof of first-revision moving footprint repair.
Same Linux guest limits and isolated TMPDIR as ink_regions.py.
  tools/env ninja -C build/release -j1 pq-geometry-rows palladiond
  tools/env python3 -Bu cpp/media/tests/delivery/geometry_rows.py
"""
import os
import re
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory
from pathlib import Path

from ink_regions import (ROOT, BUILD, DAEMON, IR, A, B, STEPS, RAW, REGION, SCRIPT, SOURCE,
                         build, digest, need, backing_files)

CPU = BUILD / "bin/pq-geometry-rows"


def main(root):
    need(digest(SCRIPT) == SOURCE, "wrong illustration")
    src = SCRIPT.read_bytes()
    script = root/"scene.py"
    rt = root/"r"
    rt.mkdir(mode=0o700)
    os.environ.update(PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(root/"cache"),
                      PALLADION_BLOB_ROOT=str(root/"blobs"), PALLADION_DAEMON=str(DAEMON),
                      PALLADION_DAEMON_IDLE_EXIT="60", PALLADION_SELF_CHECK="1", PALLADION_PLD_IR=str(IR),
                      TMPDIR=str(root), PYTHONDONTWRITEBYTECODE="1",
                      OMP_NUM_THREADS="1", MKL_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1")
    sys.path.insert(0, str(ROOT/"python"))
    from palladion.client import Client
    client = Client(daemon=DAEMON)
    need(client.socket.parent == rt, "private runtime required")

    def staged(name, data):
        script.write_bytes(data)
        try:
            return build(root, script, name)
        finally:
            client.stop(wait=30)

    def run(mode, version, prior=()):
        pkg, (identity, sha, keys) = version
        need(digest(pkg) == sha, "mutated package")
        result = sp.run([CPU, mode, pkg, identity, *keys, *prior], cwd=root, stdout=sp.PIPE,
                        text=True, timeout=120)
        print(result.stdout, end="")
        result.check_returncode()
        need([int(p) for p in re.findall(r"^position=(\d+)", result.stdout, re.M)] == list(range(A, B)),
             "frame order")
        return result.stdout

    def field(out, key):
        return int(re.search(rf"^TOTAL .*?\b{key}=(\d+)", out, re.M)[1])

    def sizes(names):
        return sum((root/name).stat().st_size for name in names)

    # Cold is sealed before staging the real C11 edit. No old evaluation
    # inputs to the repair process: only the four checked source keys.
    original = staged("candidate-original", src)
    cold = run("cold", original)
    base = ("old.idx", "old.tiles", "old.support", "old.directory")
    seal = {name: digest(root/name) for name in base}
    lift = b"APPROACH_LIFT = 35"
    need(src.count(lift) == 1, "unrecognized C11 lift")
    changed = src.replace(lift, b"APPROACH_LIFT = 105")
    edit = staged("candidate-edit", changed)
    need(not set(original[1][2]).intersection(edit[1][2]) and original[1][0] != edit[1][0],
         "whole-key hit")
    patch = run("repair", edit, original[1][2])
    delta = ("edit.idx", "edit.tiles")
    seal.update({name: digest(root/name) for name in delta})
    print("SEALED before independent rebuild", seal)
    need(field(cold, "written_B") == sizes(base) and field(patch, "written_B") == sizes(delta),
         "backing not priced")
    need(field(patch, "read_B") == sizes(("old.idx", "old.support", "old.directory")) +
         field(patch, "obsolete_B"), "repair read outside donor set")
    need(0 < field(patch, "input_B") < RAW and field(patch, "input_B") % REGION == 0 and
         field(patch, "input_B") == field(patch, "decode_B"), "not a partial repair")
    need(0 < field(patch, "swept_rows") < (B-A)*STEPS*270 and
         field(patch, "swept_rows") == field(patch, "union_rows")*STEPS and
         field(patch, "resolved_sites") == field(patch, "union_tiles")*STEPS*64*4 and
         field(patch, "expanded_draws") < field(cold, "expanded_draws"), "not selective preparation")
    for mode, name, candidate, data in (("check-original", "old", original, src),
                                        ("check-edit", "edit", edit, changed)):
        ref = staged("reference-"+name, data)
        need(ref[1] == candidate[1], "non-deterministic package, file SHA or ordered keys")
        out = run(mode, ref)
        if name == "edit":
            need("REFUSED new-only" in out and field(out, "new_only_wrong_pixels") > 0,
                 "no stale departure witness")
    need(all(digest(root/name) == pin for name, pin in seal.items()), "mutated intermediate")
    controls = [backing_files(root, name) for name in ("old", "edit")]
    print("BACKING cold/repair/combined_B", sizes(base), sizes(delta), sizes(base+delta),
          "whole", *controls, sum(controls), "inc_directories_obsolete_retained",
          "verification_only_negative_B", sizes(("omitted.test",)),
          "separate_seal_reads_B", 2*sizes(base+delta))
    print("PASS two independently rebuilt ordered RGBA windows; stock export still owes",
          B-A, "inputs", RAW, "RGBA_B; children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    tmp = Path(os.environ["TMPDIR"])
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "need one pinned CPU and nice 18")
    need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "short private TMPDIR")
    need(all(tool.is_file() for tool in (CPU, DAEMON, IR)), "missing binaries")
    with TemporaryDirectory(prefix="gr-", dir=tmp.resolve()) as scratch:
        main(Path(scratch))
