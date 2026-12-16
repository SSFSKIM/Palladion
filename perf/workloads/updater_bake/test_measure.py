"""Self-check of measure.py's parity function and exit code, on synthetic `pld-ir evaluate` and
`dump` output (no pld-ir needed; it imports the SDK, so it runs under tools/env). From a checkout root:

    tools/env python3 perf/workloads/updater_bake/test_measure.py

The fixtures follow the IR's contract: `parent` is a composition index, -1 for a root, lower than
the node's own; `id` is a hash of the parent's id and the local key, unrelated to the index.
"""

from __future__ import annotations

import hashlib
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import measure  # noqa: E402


def tree(*specs):
    """specs: (name, parent name or None, key or None). Returns (nodes, ids by name)."""
    nodes, ids, index, ordinal = [], {}, {}, {}
    for name, parent, key in specs:
        pid = ids[parent] if parent else 0
        local = key if key is not None else f"Group#{ordinal.setdefault((parent, 'Group'), 0)}"
        if key is None:
            ordinal[(parent, "Group")] += 1
        ids[name] = int.from_bytes(hashlib.blake2b(f"{pid}/{local}".encode(), digest_size=8).digest(), "big")
        n = {"id": ids[name], "parent": index[parent] if parent else -1}
        if key is not None:
            n["key"] = key
        index[name] = len(nodes)
        nodes.append(n)
    return nodes, ids


def rec(world="w", visible=True, opacity="1", props=None):
    return {"world": world, "visible": visible, "opacity": opacity, "properties": props or {}, "geometry": "g"}


def frames(ids, **over):
    return [{str(i): over.get(name, rec()) for name, i in ids.items()}]


def run(t, tf, b=None, bf=None, declared=()):
    b, bf = b if b is not None else t, bf if bf is not None else tf
    return measure.compare(t[0], tf, b[0], bf, [measure.declared("test", d) for d in declared])


TWO = (("p", None, "p"), ("q", None, "q"), ("px", "p", "x"), ("qx", "q", "x"))


class Parity(unittest.TestCase):
    def test_equal(self):
        t = tree(("a", None, "a"))
        self.assertNotIn("failures", run(t, frames(t[1])))

    def test_inherited_opacity_is_not_masked_by_the_local_property(self):
        t = tree(("a", None, "a"))
        r = run(t, frames(t[1], a=rec(opacity="1", props={"opacity": ["0x1"]})),
                bf=frames(t[1], a=rec(opacity="0", props={"opacity": ["0x1"]})))
        self.assertEqual([(f["property"], f["node"]) for f in r["failures"]], [("inherited_opacity", ["a"])])

    def test_inherited_visible_and_local_visible_are_distinct(self):
        t = tree(("a", None, "a"))
        r = run(t, frames(t[1], a=rec(visible=True, props={"visible": ["0x1"]})),
                bf=frames(t[1], a=rec(visible=False, props={"visible": ["0x0"]})))
        self.assertEqual(sorted(f["property"] for f in r["failures"]), ["inherited_visible", "visible"])

    def test_declared_local_opacity_does_not_cover_the_inherited_one(self):
        t = tree(("a", None, "a"))
        r = run(t, frames(t[1], a=rec(opacity="1", props={"opacity": ["0x1"]})),
                bf=frames(t[1], a=rec(opacity="0", props={"opacity": ["0x0"]})),
                declared=[{"key": "a", "property": "opacity", "frames": [0], "named": "n"}])
        self.assertEqual([f["property"] for f in r["failures"]], ["inherited_opacity"])

    def test_same_key_under_two_parents_compares_both(self):
        t = tree(*TWO)
        r = run(t, frames(t[1], px=rec(world="a")), bf=frames(t[1], px=rec(world="b")))
        self.assertEqual([f["node"] for f in r["failures"]], [["p", "x"]])

    def test_key_path_declaration_names_one_of_two(self):
        t = tree(*TWO)
        r = run(t, frames(t[1], px=rec(world="a"), qx=rec(world="b")),
                bf=frames(t[1], px=rec(world="c"), qx=rec(world="d")),
                declared=[{"key": ["p", "x"], "property": "world", "frames": [0], "named": "n"}])
        self.assertEqual([f["node"] for f in r["failures"]], [["q", "x"]])

    def test_bare_key_declaration_is_refused_when_ambiguous(self):
        t = tree(*TWO)
        with self.assertRaisesRegex(measure.BuildFailed, "declare it by its key path"):
            run(t, frames(t[1]), declared=[{"key": "x", "property": "world", "frames": [0], "named": "n"}])

    def test_bare_key_declaration_does_not_excuse_the_other_node(self):
        t = tree(("p", None, "p"), ("px", "p", "x"), ("y", None, "y"), ("qx", "y", "z"))
        r = run(t, frames(t[1], px=rec(world="a"), qx=rec(world="b")),
                bf=frames(t[1], px=rec(world="a"), qx=rec(world="c")),
                declared=[{"key": "x", "property": "world", "frames": [0], "named": "n"}])
        self.assertEqual([f["node"] for f in r["failures"]], [["y", "z"]])
        self.assertIn("stale_declarations", r)

    def test_sibling_duplicate_key_is_refused(self):
        a = {"id": 7, "parent": -1, "key": "x"}
        with self.assertRaisesRegex(measure.BuildFailed, "ambiguous node identity"):
            run(([a, dict(a)], {}), [{"7": rec()}])

    def test_a_key_that_looks_synthetic_is_a_key(self):
        t = tree(("h", None, "#0"))
        r = run(t, frames(t[1], h=rec(world="a")), bf=frames(t[1], h=rec(world="b")))
        self.assertEqual([f["node"] for f in r["failures"]], [["#0"]])

    def test_keyed_child_of_unkeyed_group_is_compared_when_shapes_differ(self):
        t = tree(("g", None, None), ("k", "g", "k"))
        b = tree(("e", None, "extra"), ("g", None, None), ("k", "g", "k"))
        tf = frames(t[1], k=rec(world="a"))
        bf = frames(b[1], k=rec(world="b"))
        r = run(t, tf, b, bf)
        self.assertEqual([(f["what"], f["node"]) for f in r["failures"]],
                         [("node missing", ["extra"]), ("differs", [{"index": 0}, "k"])])

    def test_structural_change_above_a_keyed_node_fails_loudly(self):
        # an extra unkeyed group ahead of g shifts g's ordinal, so k's id changes: a missing and an
        # extra node, never a silent pass or a match by key
        t = tree(("g", None, None), ("k", "g", "k"))
        b = tree(("x", None, None), ("g", None, None), ("k", "g", "k"))
        r = run(t, frames(t[1]), b, frames(b[1]))
        self.assertEqual(sorted((f["what"], f["in"]) for f in r["failures"]),
                         [("node missing", "baked"), ("node missing", "traced")])

    def test_unkeyed_nodes_compared_by_index_when_shape_equal(self):
        t = tree(("g", None, None), ("h", None, None))
        r = run(t, frames(t[1], h=rec(world="a")), bf=frames(t[1], h=rec(world="b")))
        self.assertEqual([f["node"] for f in r["failures"]], [[{"index": 1}]])


class ExitCode(unittest.TestCase):
    def summary(self, **kw):
        return {"parity_failures": [], "other_failures": [], **kw}

    def test_clean_and_informational_statuses_exit_zero(self):
        self.assertEqual(measure.exit_code(self.summary(a_bake_refusals=[{"scene": "s"}], already_bake=["t"]),
                                           sys.executable), 0)

    def test_parity_failure_exits_nonzero(self):
        self.assertEqual(measure.exit_code(self.summary(parity_failures=["s"]), sys.executable), 1)

    def test_other_failure_exits_nonzero(self):
        self.assertEqual(measure.exit_code(self.summary(other_failures=[{"scene": "s", "status": "error"}]),
                                           sys.executable), 1)

    def test_timed_failure_exits_nonzero(self):
        self.assertEqual(measure.exit_code(self.summary(timed_failures=[{"scene": "s"}]), sys.executable), 1)

    def test_missing_pld_ir_exits_nonzero(self):
        self.assertEqual(measure.exit_code(self.summary(), "/nonexistent/pld-ir"), 2)


if __name__ == "__main__":
    unittest.main()
