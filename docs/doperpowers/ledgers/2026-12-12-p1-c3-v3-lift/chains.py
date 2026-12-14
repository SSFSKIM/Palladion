"""Scratch: which owners' remedy chains, applied as worded, meet the silent remover's refusal
(the recorded scenes, their fade-at-end variants, the hand remedy flows, gen0434)."""
import sys, tempfile, json, runpy
from pathlib import Path
sys.path.insert(0, "python")
from palladion.timeline import presence as PR, owners as O
from palladion.timeline.compile import Compiler
from palladion.timeline.tests import test_owners as T
tmp = Path(tempfile.mkdtemp(prefix="chains"))
hits, errs = {}, {}
def chain(script, name):
    p = tmp / f"{name}.py"
    try:
        _, met, other = T._remedied(script, p, name)
    except Exception as e:
        errs[name] = repr(e)[:200]; return
    sil = [(lab, str(e)) for lab, e, _ in met if isinstance(e, PR.SilentRemover)]
    if sil:
        hits[name] = {"silent": sil, "before": [type(e).__name__ for _, e, _ in met]}
for case in [T.RECORD_CASES[n] for n in T.GENERATED] + T.MANIM["cases"]:
    name = case["name"]
    if not T._writable(case):
        continue
    s = T.Script(case); p = tmp / f"{name}.py"
    if not T._built_today(p, s):
        continue
    chain(s, name)
    for group, _ in case["groups"]:
        v = T.Script({**case, "steps": [*case["steps"], ["play", [{"a": "FadeOut", "m": group, "label": "end"}]]]})
        v.fixed, v.after = dict(s.fixed), set(s.after); v.added = {k: list(x) for k, x in s.added.items()}
        vp = tmp / f"{name}_{group}.py"; vp.write_text(v.source()[0])
        try:
            ns = runpy.run_path(str(vp))
            if Compiler(ns["s"]).owners.stopped is not None: continue
            ns["s"].to_wire(); continue
        except O.OwnerRefused:
            chain(v, f"{name}+FadeOut({group})")
        except Exception:
            continue
for name in ["fg_hand", "gen0434"]:
    case = T._hand_remedy(name) if name == "fg_hand" else T.RECORD_CASES[name]
    chain(T.Script(case), name)
json.dump({"hits": hits, "errors": errs}, open(sys.argv[1], "w"), indent=1)
print(len(hits), sorted(hits), len(errs))
