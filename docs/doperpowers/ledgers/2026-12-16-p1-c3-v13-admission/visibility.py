"""P2's bake/clock/return samples and every updater golden, with no guard switched off.

Run at the checkout root under tools/env with PALLADION_PLD_IR set. Pass
--grid to include every release-parity case rather than just P2's sample,
or --exemption for only the 60 release-parity exemption rows.
"""

import json
import sys
import tempfile
from pathlib import Path

P2 = Path(__file__).resolve().parents[1] / "2026-12-15-p1-c3-v10-visibility/p2"
sys.path.insert(0, str(P2 / "harness"))
import admit  # noqa: E402


def actual(make, sites, qualnames, fam, notes):
    from palladion.animation import bake
    from palladion.ir.diagnostics import DiagnosticError

    scene = make()
    try:
        wire, check = bake.compiled(scene, for_build=True)
    except DiagnosticError as exc:
        if exc.code != "BAKE_NEEDS_RUNNER":
            raise
        samples = bake.record(make())
        scene = make()
        bake.provide(scene, samples)
        wire, check = bake.compiled(scene, for_build=True)
    return scene, (wire, check)


def checked(compilation, tmp):
    from palladion.animation import bake

    wire, check = compilation
    ok, result = engine_build(wire, tmp)
    if ok:
        bake.accept(check, result)
    return ok, result


engine_build = admit.common.engine_build


def sample():
    if "--exemption" in sys.argv:
        for case in admit.populations.ids("grid"):
            if case.startswith("release_parity_exemption/"):
                yield "grid", case, "control"
        return
    seen = set()
    for path in ("jobs.jsonl", "grid_refuse_held_extra.jsonl"):
        for line in (P2 / "results" / path).read_text().splitlines():
            job = json.loads(line)
            pop, case = job["pop"], job["case"]
            if pop not in ("grid", "updater_calls"):
                continue
            seen.add((pop, case))
            yield pop, case, job["family"]
    for pop in ("updater_calls", "grid") if "--grid" in sys.argv else ("updater_calls",):
        for case in admit.populations.ids(pop):
            if (pop, case) not in seen:
                yield pop, case, "control"


def main():
    # These are P2's readers; replace only its switch, not a line in the SDK.
    admit._build_admitted = actual
    admit.common.engine_build = checked
    with tempfile.TemporaryDirectory() as tmp:
        for pop, case, family in sample():
            row = {"pop": pop, "case": case, "family": family}
            try:
                row["measure"] = admit.READERS[pop](case, {"sites": [], "family": family}, {}, Path(tmp))
            except Exception as error:
                w = admit.common.where(error)
                row["refused" if w["deliberate"] else "error"] = w["cls"]
            print(json.dumps(row, sort_keys=True), flush=True)


if __name__ == "__main__":
    main()
