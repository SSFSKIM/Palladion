"""test_release_adds' shapes and the third read's four kinds, each on the default arm (the
scene-list model's, since C3 AD17's stage C) and on the tree's (`listpresence.TREE`), built by
the engine and read at every frame against the release's record (`release_adds_manim.json`).
`member_replaced_then_owner` and `copy_source_then_owner` differ only during their morph, whose
node the release names by its mobject (`p`, `t`) and the package draws unkeyed: same slot.
Run from a checkout's root under tools/env, pld-ir found as the solve finds it:
python3 third_read.py > third_read.out"""
import json, sys, tempfile
from pathlib import Path
import palladion as P
from palladion import timeline as TL
from palladion.timeline import listpresence as LP, compile as C
from palladion.timeline.tests import test_release_adds as T, remove_standin
from palladion.timeline.tests.conftest import PldIr
import pytest

mp = pytest.MonkeyPatch(); Remove = remove_standin.install(mp)
T.SHAPES.update({
    "member_removed_then_owner": ((), lambda o: [P.Indicate(o["p"]), Remove(o["p"]), P.FadeOut(o["g"])]),
    "member_replaced_then_owner": ((), lambda o: [P.Indicate(o["p"]), P.ReplacementTransform(o["p"], o["t"]), P.FadeOut(o["g"])]),
    "copy_source_then_owner": ((), lambda o: [P.TransformFromCopy(o["p"], o["t"]), P.FadeOut(o["g"])]),
    "no_frame_remover": ((), lambda o: [P.Indicate(o["x"]), P.FadeOut(o["a"], run_time=0.05), T.WAIT]),
})
# the Remove's play draws no row in the release (a callable there): mark it like a wait of no length
real_release = T.release
def release(name):
    if name != "member_removed_then_owner":
        return real_release(name)
    rows = T.RECORD[name]; out = []
    for k, t, d in rows:
        if k == 0: out.append((round(t * 10), d))
        elif k == 2: out.append((10 + round(t * 10), d))
    return out + [(20, rows[-1][2])]
T.release = release
from palladion.timeline import solve
exe = solve.tool()
init = C.Compiler.__init__
res = {}
for name in T.SHAPES:
    for arm_name, arm in (("model", None), ("tree", LP.TREE)):
        real_tw = TL.Scene.to_wire
        if arm is not None:
            TL.Scene.to_wire = lambda self, _arm=arm, **kw: self._to_wire(_arm, **kw)
        try:
            d = T.differences(PldIr(exe, Path(tempfile.mkdtemp())), name)
            res[f"{name}:{arm_name}"] = "equal" if not d else f"{len(d)} frames differ, first {d[0]}"
        except AssertionError as e:
            res[f"{name}:{arm_name}"] = "engine rejects: " + str(e).strip().splitlines()[-1][:200]
        except Exception as e:
            res[f"{name}:{arm_name}"] = f"refused: {type(e).__name__}: {str(e)[:220]}"
        TL.Scene.to_wire = real_tw
for k, v in res.items(): print(k, "->", v)
