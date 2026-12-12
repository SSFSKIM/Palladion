"""The census over the recorded cases (C3 AD17 stage A, ratchet independence (b)), engine-free:
each boundary where presence's two verdicts differ (the tree's and the model's, each read
through `listdiff.compare`), by `listdiff.causes`' class, with the side the pinned Manim's
record agrees with. Prints JSON. Usage: python3 -m palladion.timeline.tests.listcensus.corpus"""

import collections
import json

import palladion.timeline.presence as PR
from palladion.timeline.tests import arms as A, listdiff as LD


def main() -> dict:
    real = PR.PresenceMixin.presence
    seen: dict = {}

    def spy(self):
        real(self)
        seen["v"] = self.model_verdicts

    PR.PresenceMixin.presence = spy
    classes, who, stops = collections.Counter(), collections.Counter(), collections.Counter()
    compiled = decided = 0
    try:
        for case in LD.cases().values():
            try:
                sc = LD.scene_of(case)
                wt = sc._to_wire(None)
            except Exception:  # noqa: BLE001 - refused on the default arm: not compiled
                continue
            compiled += 1
            v = seen["v"]
            if v.stop:
                stops[v.stop.split(":")[0][:70]] += 1
                continue
            decided += 1
            holders: list = []
            bt = LD.compare(case, sc, wt, holders)
            sm = LD.scene_of(case)
            bm = LD.compare(case, sm, sm._to_wire(A.MODEL))
            for (k, kind, f, want, gt), (_, _, _, _, gm) in zip(bt, bm, strict=True):
                if gt == gm:
                    continue
                right = "model" if gm == want else "tree" if gt == want else "neither"
                who[right] += 1
                for c in LD.causes([(k, kind, f, want, gt)], holders) or ["(the tree's read matches)"]:
                    classes[f"{c} [record agrees with: {right}]"] += 1
    finally:
        PR.PresenceMixin.presence = real
    return {"cases": len(LD.cases()), "compiled": compiled, "decided": decided, "stops": dict(stops),
            "differing_boundaries": sum(who.values()), "record_agrees_with": dict(who),
            "classes": dict(classes.most_common())}


if __name__ == "__main__":
    print(json.dumps(main(), indent=1))
