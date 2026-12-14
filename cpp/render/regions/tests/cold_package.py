"""Local CPU trial. After building pld-ir and pld-hold-probe:
tools/env tools/measure python3 cpp/render/regions/tests/cold_package.py 6

Cold = a new process, not a flushed disk cache. Ready = a separate, single-use Python
process given one of three trusted fixtures only after it imported the SDK and NumPy.
Both arms pay startup; only ready can overlap it with work before a request.
No daemon, frame cache, GPU or sink here. The last observation is a graph key, not a preview.
"""
import sys
from time import perf_counter_ns as now

entered = now()
if sys.argv[1:2] == ["--child"]:
    import numpy
    from palladion.core import Scene
    imported = now()
    if len(sys.argv) == 2:
        import resource
        peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
        print("ready", peak / (2**20 if sys.platform == "darwin" else 1024), flush=True)
        sys.argv = sys.stdin.read().splitlines()
    else:
        sys.argv = sys.argv[2:]
    script = sys.argv[0]
    write = Scene.write_wire

    def timed(scene, path):
        before = now()
        write(scene, path)
        after = now()
        print(entered, imported, start, before, after, flush=True)

    Scene.write_wire = timed
    start = now()
    with open(script, "rb") as f:
        code = compile(f.read(), script, "exec")
    exec(code, {"__name__": "__main__", "__file__": script})
    sys.exit()

import hashlib
import json
import os
from pathlib import Path
from statistics import median
import subprocess as sp
import tempfile

release = Path("build/release")
probe = release / "cpp/render/regions/pld-hold-probe"
cases = {
    "hold": ("cpp/render/regions/tests/hold_scene.py", "hold.wire", [], 67),
    "pan": ("perf/workloads/cut_plots/cost_plots_scene.py", "cost_plotscut_pan.wire", ["pan", "plotscut"], 17),
    "dense": ("perf/workloads/static_paths/static_paths.py", "static_paths.wire", [], 0),
}


def sample(case, check, reverse):
    script, name, flags, position = cases[case]
    with tempfile.TemporaryDirectory(dir=release, prefix="n4-cold-") as tmp:
        wire = Path(tmp) / name
        args = [script, str(wire) if case == "hold" else tmp, *flags]
        if check:
            sp.run([sys.executable, *args], check=True)
            control = wire.read_bytes()
            wire.unlink()
        outputs = {}
        for ready in (reverse, not reverse):
            launch = now()
            with sp.Popen([sys.executable, __file__, "--child", *([] if ready else args)],
                          stdin=sp.PIPE, stdout=sp.PIPE) as p:
                try:
                    request = launch
                    if ready:
                        state, rss = p.stdout.readline().split()
                        if state != b"ready":
                            raise ValueError("no ready signal from the prestarted interpreter")
                        request = now()
                        p.stdin.write(("\n".join(args) + "\n").encode())
                    p.stdin.close()
                    entry, imports, begin, write, done = map(int, p.stdout.readline().split())
                    receipt = now()
                    if p.wait() or not launch <= entry <= imports <= begin <= write <= done <= receipt:
                        raise ValueError("child failed or clocks not comparable")
                    if ready and not imports <= request <= begin:
                        raise ValueError("the ready arm started work before request")
                finally:
                    p.stdin.close()
            outputs[ready] = (entry-launch, imports-entry, begin-max(imports, request), write-begin,
                              done-write, receipt-done, receipt-request, wire.read_bytes())
            if ready == reverse:
                wire.unlink()
        if outputs[True][-1] != outputs[False][-1] or (check and control != outputs[True][-1]):
            raise ValueError("a different Python path changed the wire")
        package = Path(tmp) / "scene.pldn"
        ir_start = now()
        sp.run([release / "cpp/ir/pld-ir", "build", wire, "-o", package], check=True, stdout=sp.PIPE)
        built = now()
        fields = {"ir_process": built-ir_start}
        for ready, data in outputs.items():
            prefix = "ready_" if ready else ""
            if sum(data[2 if ready else 0:6]) != data[6]:
                raise ValueError("incomplete split")
            for k, v in zip(("launch", "imports", "setup", "scene", "wire", "notify", "to_wire"), data[:-1], strict=True):
                fields[prefix+k] = v
        result = {k: v/1e6 for k, v in fields.items()}
        result["prestarted_peak_MiB"] = float(rss)
        for steps in ((8, 1) if reverse else (1, 8)):
            row = json.loads(sp.check_output([probe, "--cold", package, str(position), str(steps)]))
            if row["steps"] != steps or row["position"] != position or len(bytes.fromhex(row["key"])) != 32:
                raise ValueError("wrong keyed frame")
            if row["key"] != row["again_key"] or not (0 < row["open"] <= row["to_key"]):
                raise ValueError("wrong repeated key or clock")
            result.update({f"{steps}_{k}": v for k, v in row.items() if k not in ("key", "again_key", "steps", "position")})
            result[f"{steps}_key"] = row["key"]
        result["package"] = hashlib.sha256(package.read_bytes()).hexdigest()
        return result


if __name__ == "__main__":
    takes = int(sys.argv[1]) if len(sys.argv) > 1 else 6
    samples = {c: [] for c in cases}
    for i in range(takes):
        order = list(cases)
        order = order[i%3:] + order[:i%3]
        for c in reversed(order) if i%2 else order:
            row = sample(c, i == 0, bool(i%2))
            print(json.dumps(dict(case=c, take=i, load=os.getloadavg()[0], **row)), flush=True)
            samples[c].append(row)
    for c, rows in samples.items():
        for k in ("package", "1_key", "8_key"):
            if len({r[k] for r in rows}) != 1:
                raise ValueError(f"{c}: {k} differs between fresh processes")
        print(c, {k: round(median(r[k] for r in rows), 3) for k in rows[0] if isinstance(rows[0][k], (float, int))})
