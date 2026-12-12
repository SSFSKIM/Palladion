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


with using_measure_provider(TypesetToolProvider(typeset_tool())):
    for name in names:
        sys.argv = [str(ROOT / "examples" / name / "scene.py")]
        try:
            ns = runpy.run_path(f"examples/{name}/scene.py", run_name="supported_example")
            sc = ns["scene"] if "scene" in ns else ns["build"]()
        except Exception as e:  # noqa: BLE001
            print(json.dumps({"example": name, "error": f"{type(e).__name__}: {str(e)[:200]}"}), flush=True)
            continue
        grab.clear()
        rec = {"example": name, **SP.measure(sc, os.environ["PALLADION_PLD_IR"], A.MODEL, lambda: grab.get("stop"))}
        print(json.dumps(rec), flush=True)
