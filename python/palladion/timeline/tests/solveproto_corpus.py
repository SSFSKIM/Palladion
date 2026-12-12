"""PROTOTYPE (never a slot): over the recorded cases (listdiff's), each compile's model verdict
today and with the build's solve. Usage: python3 -m palladion.timeline.tests.solveproto_corpus OUT.jsonl"""
import hashlib, json, os, sys

import palladion.timeline.presence as PR
from palladion.timeline import solve_proto as SP
from palladion.timeline.tests import arms as A, listdiff as LD


def main(out):
    exe = os.environ["PALLADION_PLD_IR"]
    real = PR.PresenceMixin.presence
    grab = {}

    def spy(self):
        real(self)
        if getattr(self, "arm", None) is A.MODEL:
            grab["stop"] = None if self.model_verdicts is None else self.model_verdicts.stop
        grab.setdefault("stop", None)

    PR.PresenceMixin.presence = spy

    with open(out, "w") as f:
        for name, case in LD.cases().items():
            try:
                sc = LD.scene_of(case)
                sc._to_wire(None)
            except Exception:  # noqa: BLE001 - refused on the default arm: not compiled
                continue
            sc = LD.scene_of(case)
            rec = {"case": name, **SP.measure(sc, exe, A.MODEL, lambda: grab.get("stop"))}
            grab.clear()
            f.write(json.dumps(rec) + "\n")


if __name__ == "__main__":
    main(sys.argv[1])
