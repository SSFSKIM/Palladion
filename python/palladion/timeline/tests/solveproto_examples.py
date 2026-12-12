"""PROTOTYPE (never a slot): each supported example's model verdict today and with the build's
solve, as test_supported_bytes compiles it. Usage: python3 -m palladion.timeline.tests.solveproto_examples"""
import hashlib, json, os, runpy, sys
from pathlib import Path

import palladion.timeline.presence as PR
from palladion.mobject import using_measure_provider
from palladion.tex.structure import TypesetToolProvider, typeset_tool
from palladion.timeline import solve_proto as SP
from palladion.timeline.tests import arms as A

ROOT = Path.cwd()
names = [l.split()[0] for l in (ROOT / "examples/SUPPORTED").read_text().splitlines() if l.strip() and not l.startswith("#")]
real, grab = PR.PresenceMixin.presence, {}


def spy(self):
    real(self)
    if getattr(self, "arm", None) is A.MODEL:
        grab["stop"] = None if self.model_verdicts is None else self.model_verdicts.stop


PR.PresenceMixin.presence = spy


def side(sc):
    grab.clear()
    try:
        w = sc._to_wire(A.MODEL)
        return {"stop": grab.get("stop"), "sha": hashlib.sha256(w).hexdigest()[:16]}
    except Exception as e:  # noqa: BLE001
        return {"stop": f"raised {type(e).__name__}: {str(e)[:300]}", "sha": None}


with using_measure_provider(TypesetToolProvider(typeset_tool())):
    for name in names:
        sys.argv = [str(ROOT / "examples" / name / "scene.py")]
        try:
            ns = runpy.run_path(f"examples/{name}/scene.py", run_name="supported_example")
            sc = ns["scene"] if "scene" in ns else ns["build"]()
        except Exception as e:  # noqa: BLE001
            print(json.dumps({"example": name, "error": f"{type(e).__name__}: {str(e)[:200]}"}), flush=True)
            continue
        frames = SP.solved(sc, os.environ["PALLADION_PLD_IR"])
        rec = {"example": name, "today": side(sc), "solved": frames is not None}
        if frames is not None:
            with SP.using(frames):
                rec["proto"] = side(sc)
        else:
            rec["why"] = SP.last_reason[0]
        print(json.dumps(rec), flush=True)
