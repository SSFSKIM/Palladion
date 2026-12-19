"""Records `manim_part_groups.json`: Manim CE 0.20.1's groups for the part rule's cases of
`test_tex_paragraph.py` (K3 2b), each part's glyphs (and each isolated group's) in Manim's
order, as ink boxes (left, bottom, right, top) in Manim's units, the `Tex` centred on its
ink. A case Manim cannot compile is recorded with its error.

Run with the pinned Manim and its TeX, not from this repository's environment:
    python -I record_manim_part_groups.py <scratch directory>
which writes <scratch directory>/groups.json (Manim's media go under it too)."""
import json
import os
import sys

from manim import Tex, config

out_dir = sys.argv[1]
config.media_dir = os.path.join(out_dir, "media")
config.verbosity = "ERROR"


def box(m):
    return [round(float(v), 5) for v in (m.get_left()[0], m.get_bottom()[1], m.get_right()[0], m.get_top()[1])]


cases = {
    "frac": ([r"$\frac{a", r"}{b}$"], {}),
    "sqrt": ([r"$\sqrt{", r"a}$"], {}),
    "sum_limits": ([r"$\sum\limits_{i}^{", r"n}$"], {}),
    "frac_isolate_a": ([r"$\frac{a}{b}$"], {"substrings_to_isolate": ["a"]}),
    "frac_isolate": ([r"$\frac{x}{y}$"], {"substrings_to_isolate": ["x"]}),
}
rec = {}
for name, (strings, kw) in cases.items():
    try:
        t = Tex(*strings, **kw)
    except Exception as e:
        rec[name] = {"strings": strings, "kwargs": kw, "error": str(e).splitlines()[0].split(". See")[0]}
        continue
    entry = {"strings": strings, "kwargs": kw, "ink": box(t),
             "parts": [[box(g) for g in p.submobjects] for p in t.submobjects],
             "groups": {}}
    for tex_str, gid in t.matched_strings_and_ids:
        g = t.id_to_vgroup_dict.get(gid)
        entry["groups"][gid] = {"tex": tex_str, "glyphs": None if g is None else [box(x) for x in g.submobjects]}
    rec[name] = entry
open(os.path.join(out_dir, "groups.json"), "w").write(json.dumps(rec, indent=1) + "\n")
