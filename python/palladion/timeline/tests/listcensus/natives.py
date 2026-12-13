"""The census's native-shaped scenes (C3 AD17 stage A), made from the recorded cases: each
case's timeline as one branch of a Parallel beside a long Wait (a narration's stand-in) and
an anchored animation of one of its shapes or of a new one, so that branches the tree leaves
unordered meet the case's plays.
Usage, under the census plugin: pytest -p palladion.timeline.tests.listcensus.plugin
python/palladion/timeline/tests/listcensus/natives.py (not collected by the suite)."""
import pytest
import palladion as P
from palladion import timeline as TL
from palladion.timeline.tests import listdiff as LD

CASES = LD.cases()
KINDS = ["indicate", "fadein_new", "fadeout", "fadein_same"]


def native_scene(name: str, kind: str):
    """The case's scene, its timeline one branch of a Parallel beside a long Wait and an
    anchored animation of `kind`."""
    case = CASES[name]
    from palladion.timeline.tests.test_owners import Script
    ns: dict = {}
    exec(compile(Script(case).source()[0], f"<{name}>", "exec"), ns)
    for n in case["leaves"]:
        ns[n].node.key = n
    s = ns["s"]
    old = s.timeline
    shapes = list(case["leaves"])
    import zlib
    k = zlib.crc32(f"{name}{kind}".encode())
    handle = ns[shapes[k % len(shapes)]]
    at = 0.5 + (k % 7) * 0.5
    if kind == "indicate":
        extra = P.Indicate(handle).at(at)
    elif kind == "fadein_new":
        extra = P.FadeIn(P.Dot(key="native_dot")).at(at)
    elif kind == "fadeout":
        extra = P.FadeOut(handle).at(at)
    else:
        extra = P.FadeIn(handle).at(at)
    s._timeline = None
    s.timeline = TL.Parallel(TL.Wait(8), old, extra)
    return s


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("name", list(CASES))
def test_native(name, kind):
    s = native_scene(name, kind)
    try:
        s.to_wire()
    except Exception:
        pytest.skip("refused")

