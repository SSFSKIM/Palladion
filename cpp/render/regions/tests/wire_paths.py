"""Local, CPU only. tools/env tools/measure python3 cpp/render/regions/tests/wire_paths.py

Within one SDK emission: test equal path data before writing its resource FlatBuffer.
No SDK change, no key shared across emissions, no change to node, property or ID writing.
"""
import importlib.util
import os
import runpy
from statistics import median
import sys
import tempfile
from time import perf_counter_ns, process_time_ns

import numpy as np
from palladion.core import Path, Scene
from palladion.core.scene import _Emitter, fb


class Early(_Emitter):
    hits = 0
    probes = 0
    payload = 0

    def __init__(self, scene):
        super().__init__(scene)
        self.paths = {}

    def _flat_resource(self, start, fields, end):
        if start is not fb.PathDataStart or self.paths is None:
            return super()._flat_resource(start, fields, end)
        (_, verbs), (_, points) = fields
        if (type(verbs) is not np.ndarray or type(points) is not np.ndarray
                or verbs.ndim != 1 or points.ndim != 1 or verbs.dtype != np.uint8 or points.dtype != np.float64
                or verbs.nbytes + points.nbytes > 4096):
            return super()._flat_resource(start, fields, end)
        self.probes += 1
        key = (verbs.tobytes(), points.tobytes())
        old = self.paths.get(key)
        if old is not None:
            self.hits += 1
            return old
        data = super()._flat_resource(start, fields, end)
        if len(self.paths) < 256 and self.payload + verbs.nbytes + points.nbytes <= 65536:
            self.paths[key] = data
            self.payload += len(key[0]) + len(key[1])
        elif self.hits * 8 < self.probes:
            # This build sees little sharing. Stop probing; even an accidental duplicate
            # shouldn't keep key construction alive on a list of unique glyphs.
            self.paths = None
        return data


def control():
    s = Scene(fps=60)
    s.timeline = s.beat(1.0)
    pts = np.array([[0., 0.], [1., 0.], [0., 1.]])
    neg = pts.copy()
    neg[0, 0] = -0.
    different = pts.copy()
    different[1, 0] = 1.00001
    for i, p in enumerate((pts, neg, pts.copy(), different, neg.copy())):
        shape = Path([0, 1, 1, 4], p)
        shape.translation = (i, 0., 0.)
        shape.fill_color = (i/5., 0., 0.)
        s.add(shape)
    expected = s.to_wire()
    trial = Early(s)
    assert trial.emit() == expected
    assert trial.hits == 2, ("each distinct byte string must be encoded once", trial.hits)
    pts[0, 1] = 0.125
    assert s.to_wire() != expected
    assert Early(s).emit() == s.to_wire()


def run(label, scene, repeats):
    expected = scene.to_wire()
    times = {t: [] for t in (_Emitter, Early)}
    work = {t: [] for t in times}
    loads = []
    for i in range(repeats):
        loads.append(round(os.getloadavg()[0], 2))
        for arm in (reversed(times) if i % 2 else times):
            start = perf_counter_ns()
            cpu = process_time_ns()
            emitter = arm(scene)
            out = emitter.emit()
            cpu_elapsed = process_time_ns() - cpu
            elapsed = perf_counter_ns() - start
            if out != expected:
                raise ValueError(f"{label}: changed wire")
            if arm is Early:
                hits, probes, payload = emitter.hits, emitter.probes, emitter.payload
            times[arm].append(round(elapsed / 1e6, 3))
            work[arm].append(round(cpu_elapsed / 1e6, 3))
            del emitter, out
    a, b = times.values()
    print(label, "load", loads, "hits/probes/key_bytes", hits, probes, payload,
          "ms", a, b, "medians", median(a), median(b), flush=True)
    x, y = work.values()
    print(label, "CPU ms", x, y, "medians", median(x), median(y), flush=True)
    if label == "dense":
        assert hits == 9900
    if label in ("unique", "short_unique", "one_hit"):
        assert payload <= 65536 and probes <= 256
        assert hits == (1 if label == "one_hit" else 0)


if __name__ == "__main__":
    control()
    repeats = int(sys.argv[1]) if len(sys.argv) > 1 else 6
    with tempfile.TemporaryDirectory(prefix="wire-path-", dir="build/release") as d:
        sys.argv = ["perf/workloads/static_paths/static_paths.py", d]
        dense = runpy.run_path(sys.argv[0])["s"]
        run("dense", dense, repeats)
        spec = importlib.util.spec_from_file_location("bench_builder", "cpp/ir/tests/py/bench_builder.py")
        bench = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(bench)
        run("unique", bench.scene(), repeats)
        # Same path count and widths, distinct on every instance instead of every 100.
        paths = [shape for group in dense.root.children for shape in group.children]
        for i, shape in enumerate(paths):
            shape.points[0] = i * 0.00001
        run("short_unique", dense, repeats)
        paths[1].points[:] = paths[0].points
        run("one_hit", dense, repeats)
