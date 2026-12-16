"""Self-check of measure.py's parity function and exit code, on synthetic `pld-ir evaluate`
output (no pld-ir needed). From a checkout root, inside tools/env:

    python3 perf/workloads/updater_bake/test_measure.py
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import measure  # noqa: E402


def rec(world="w", visible=True, opacity="1", props=None, geometry="g"):
    return {"world": world, "visible": visible, "opacity": opacity, "properties": props or {}, "geometry": geometry}


def node(i, parent=0, key=None):
    n = {"id": i, "parent": parent}
    if key is not None:
        n["key"] = key
    return n


def run(tn, tf, bn=None, bf=None, declared=()):
    return measure.compare(tn, tf, bn if bn is not None else tn, bf if bf is not None else tf,
                           [measure.declared("test", d) for d in declared])


class Parity(unittest.TestCase):
    def test_equal(self):
        nodes = [node(1, key="a")]
        frames = [{"1": rec()}]
        self.assertNotIn("failures", run(nodes, frames))

    def test_inherited_opacity_is_not_masked_by_the_local_property(self):  # finding 1
        nodes = [node(1, key="a")]
        t = [{"1": rec(opacity="1", props={"opacity": ["0x1"]})}]
        b = [{"1": rec(opacity="0", props={"opacity": ["0x1"]})}]
        r = run(nodes, t, nodes, b)
        self.assertEqual([(f["property"], f["node"]) for f in r["failures"]], [("inherited_opacity", ["a"])])

    def test_inherited_visible_and_local_visible_are_distinct(self):
        nodes = [node(1, key="a")]
        t = [{"1": rec(visible=True, props={"visible": ["0x1"]})}]
        b = [{"1": rec(visible=False, props={"visible": ["0x0"]})}]
        r = run(nodes, t, nodes, b)
        self.assertEqual(sorted(f["property"] for f in r["failures"]), ["inherited_visible", "visible"])

    def test_declared_local_opacity_does_not_cover_the_inherited_one(self):
        nodes = [node(1, key="a")]
        t = [{"1": rec(opacity="1", props={"opacity": ["0x1"]})}]
        b = [{"1": rec(opacity="0", props={"opacity": ["0x0"]})}]
        r = run(nodes, t, nodes, b, [{"key": "a", "property": "opacity", "frames": [0], "named": "n"}])
        self.assertEqual([f["property"] for f in r["failures"]], ["inherited_opacity"])
        self.assertNotIn("stale_declarations", r)

    def test_same_key_under_two_parents_compares_both(self):  # finding 2
        nodes = [node(1, key="p"), node(2, key="q"), node(3, parent=1, key="x"), node(4, parent=2, key="x")]
        t = [{"1": rec(), "2": rec(), "3": rec(world="first"), "4": rec(world="second")}]
        b = [{"1": rec(), "2": rec(), "3": rec(world="other"), "4": rec(world="second")}]
        r = run(nodes, t, nodes, b)
        self.assertEqual([f["node"] for f in r["failures"]], [["p", "x"]])

    def test_declared_key_path_names_one_of_two_same_key_nodes(self):
        nodes = [node(1, key="p"), node(2, key="q"), node(3, parent=1, key="x"), node(4, parent=2, key="x")]
        t = [{"1": rec(), "2": rec(), "3": rec(world="a"), "4": rec(world="b")}]
        b = [{"1": rec(), "2": rec(), "3": rec(world="c"), "4": rec(world="d")}]
        r = run(nodes, t, nodes, b, [{"key": ["p", "x"], "property": "world", "frames": [0], "named": "n"}])
        self.assertEqual([f["node"] for f in r["failures"]], [["q", "x"]])

    def test_sibling_duplicate_key_is_refused(self):
        nodes = [node(1, key="x"), node(2, key="x")]
        with self.assertRaisesRegex(measure.BuildFailed, "ambiguous node identity"):
            run(nodes, [{"1": rec(), "2": rec()}])

    def test_a_key_that_looks_synthetic_is_a_key(self):
        nodes = [node(1, key="#0"), node(2)]
        t = [{"1": rec(world="a"), "2": rec()}]
        b = [{"1": rec(world="b"), "2": rec()}]
        shifted = [node(2), node(1, key="#0")]  # shapes differ: only keyed nodes are compared
        r = run(nodes, t, shifted, b)
        self.assertEqual([f["node"] for f in r["failures"]], [["#0"]])

    def test_unkeyed_nodes_compared_by_index_when_shape_equal(self):
        nodes = [node(1), node(2)]
        t = [{"1": rec(), "2": rec(world="a")}]
        b = [{"1": rec(), "2": rec(world="b")}]
        r = run(nodes, t, nodes, b)
        self.assertEqual([f["node"] for f in r["failures"]], [[{"index": 1}]])


class ExitCode(unittest.TestCase):
    def summary(self, **kw):
        return {"parity_failures": [], "other_failures": [], **kw}

    def test_clean_and_informational_statuses_exit_zero(self):
        self.assertEqual(measure.exit_code(self.summary(a_bake_refusals=[{"scene": "s"}], already_bake=["t"]),
                                           sys.executable), 0)

    def test_parity_failure_exits_nonzero(self):  # finding 4
        self.assertEqual(measure.exit_code(self.summary(parity_failures=["s"]), sys.executable), 1)

    def test_other_failure_exits_nonzero(self):
        self.assertEqual(measure.exit_code(self.summary(other_failures=[{"scene": "s", "status": "error"}]),
                                           sys.executable), 1)

    def test_missing_pld_ir_exits_nonzero(self):
        self.assertEqual(measure.exit_code(self.summary(), "/nonexistent/pld-ir"), 2)


if __name__ == "__main__":
    unittest.main()
