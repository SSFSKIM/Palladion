"""Per recorded case and route (solved, windows), the default compile built by the engine and
every frame's drawn content keyed (`pld-ir keys`: view, tier1, overlay), hashed per frame.
Run from a checkout's root under tools/env: python3 engine_keys.py OUT.json [WIDTH]"""
import hashlib, json, os, subprocess, sys, tempfile
from multiprocessing import Pool
from pathlib import Path

EXE = os.environ["PALLADION_PLD_IR"]


def job(key):
    name, route = key.split("|")
    from palladion.timeline import solve as solver
    from palladion.timeline.tests import listdiff as LD

    if route == "windows":
        solver.tool = lambda: None
    tmp = Path(tempfile.mkdtemp(prefix="v3ck"))
    try:
        try:
            wire = LD.scene_of(LD.cases()[name]).to_wire()
        except Exception as e:  # noqa: BLE001
            return key, {"refused": type(e).__name__}
        (tmp / "s.wire").write_bytes(wire)
        r = subprocess.run([EXE, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")], capture_output=True, text=True)
        if r.returncode:
            return key, {"rejected": (r.stderr or r.stdout)[-200:]}
        k = subprocess.run([EXE, "keys", str(tmp / "s.pldn")], capture_output=True, text=True)
        if k.returncode:
            return key, {"unkeyed": k.stderr[-200:]}
        rows = [json.loads(l) for l in k.stdout.splitlines() if l.strip()]
        return key, {"frames": [hashlib.sha256(json.dumps([x["view"], x["tier1"], x["overlay"]]).encode()).hexdigest()[:12]
                                for x in rows]}
    finally:
        subprocess.run(["rm", "-rf", str(tmp)])


if __name__ == "__main__":
    from palladion.timeline.tests import listdiff as LD

    keys = [f"{n}|{r}" for r in ("solved", "windows") for n in LD.cases()]
    width = int(sys.argv[2]) if len(sys.argv) > 2 else 4
    with Pool(width) as p:
        res = dict(p.imap_unordered(job, keys, chunksize=4))
    json.dump(res, open(sys.argv[1], "w"))
    print(len(res), sum("frames" in v for v in res.values()))
