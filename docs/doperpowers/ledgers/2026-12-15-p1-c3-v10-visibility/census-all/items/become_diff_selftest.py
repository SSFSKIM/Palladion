"""become_diff.py's self-test (M1, 2026-12-17): the model and compare() on planted cases. Not a record.
    <python> -I become_diff_selftest.py DIR_OF_become_diff.py"""
import importlib.util
import os
import sys

import numpy as np

spec = importlib.util.spec_from_file_location("become_diff", os.path.join(sys.argv[1], "become_diff.py"))
BD = importlib.util.module_from_spec(spec)
spec.loader.exec_module(BD)


def mem(i, p, kids=(), **kept):
    return {"id": i, "cls": "VMobject", "kids": list(kids), "vm": True, "points": np.full((4, 3), float(p)),
            "style": {a: (np.ones((1, 4)) if "rgbas" in a else 1.0) for a in BD.WRITTEN},
            "kept": dict({a: None for a in BD.KEPT}, **kept)}


r = [mem(1, 0, kids=(2, 3)), mem(2, 0), mem(3, 0)]          # r = VGroup(a, b), a = 2, b = 3
o = [mem(9, 0, kids=(8, 2)), mem(8, 5), r[1]]               # VGroup(Dot at 5, a)
exp = BD.expected(r, o)
alias_pts = [float(m["points"][0, 0]) for m in exp]          # a takes 5, then b reads a's written 5
checks = {
    "alias model: a and b both end at 5": alias_pts == [0.0, 5.0, 5.0],
    "aliased() sees it": BD.aliased(r, o),
    "a copy compares clean": BD.compare(exp, exp) == [],
    "1e-12 jitter passes": BD.compare([dict(exp[0], points=exp[0]["points"] + 1e-12)], exp[:1]) == [],
    "1e-6 move is found": bool(BD.compare([dict(exp[0], points=exp[0]["points"] + 1e-6)], exp[:1])),
    "a kept attribute (z_index) is found by name": [d[1] for d in BD.compare(
        [dict(exp[0], kept=dict(exp[0]["kept"], z_index=3))], exp[:1])] == ["z_index"],
    "a written attribute is found by name": [d[1] for d in BD.compare(
        [dict(exp[0], style=dict(exp[0]["style"], stroke_width=2.0))], exp[:1])] == ["stroke_width"],
    "family length is found": bool(BD.compare(exp, exp[:2])),
    "revised (b) holds on equal families": BD.revised_b(BD.inputs(r, o))[0],
    "revised (b) fails on a point count": not BD.revised_b(BD.inputs(r, [o[0], o[1], dict(o[2], points=np.zeros((8, 3)))]))[0],
}
for t in (np.float32, np.float64):
    back = BD.from_dump(BD.to_dump(exp, {}, t), )
    checks[f"{np.dtype(t).name} dump round-trips points"] = all(
        np.allclose(b["points"], e["points"], atol=1e-9) for b, e in zip(back, exp))
for k, v in checks.items():
    print("ok  " if v else "FAIL", k)
sys.exit(0 if all(checks.values()) else 1)
