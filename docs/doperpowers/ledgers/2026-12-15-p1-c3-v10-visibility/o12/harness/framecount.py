"""framecount.py CASE...: the SDK side's frame counts of oracle cases three ways: the oracle adapter's list reading
(sdk["frames"]), the evaluated package (pld-ir evaluate), and Compiler.frames per root child (B2)."""
import sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
_a = sys.argv[1:]; sys.argv = sys.argv[:1]
import admit, populations  # noqa: E402
o = populations._oracle(); adapter, grammar = o["adapter"], o["grammar"]
for cid in _a:
    case = grammar.sample(int(cid[3:]))
    s, wire = admit._build_admitted(lambda: adapter.spell(case)[0], [], {}, "x", {})
    sdk = admit._list_reading(adapter, case, wire)
    ev = admit._GeoEv(wire, Path(tempfile.mkdtemp()))
    comp = getattr(s, "_compiler", None) or getattr(s, "compiler", None)
    per = None
    try:
        from palladion.timeline.compile import Compiler  # noqa: F401
        c = s._compile() if hasattr(s, "_compile") else None
        per = [c.frames(ch) for ch in c._root_children()[0]] if c is not None else None
    except Exception as e:  # noqa: BLE001
        per = f"n/a ({type(e).__name__}: {str(e)[:80]})"
    print(cid, "fps", case["fps"], "adapter", sdk.get("frames"), "evaluated", len(ev.frames), "B2 per root child", per)
