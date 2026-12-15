"""Gate-only pilot: a real 1080p late edit. No file or unchecked raw log leaves the host."""
import json
import os
from pathlib import Path
import tempfile

if __package__:
    from . import evidence, revision
else:
    import evidence
    import revision


def main():
    job = os.environ["PALLADION_GATE_JOB"]
    validate = job == "c11-revision-check"
    run_id = os.environ["PALLADION_GATE_RUN_ID"]
    host = os.environ["PALLADION_GATE_MACHINE"]
    out = Path(os.environ["PALLADION_ARTIFACTS"])
    plan = evidence.make_plan(revision.spec(host, "vertex_form", "master-1080p"))
    (out / "plan.json").write_text(json.dumps(plan, indent=2) + "\n")
    with tempfile.TemporaryDirectory(prefix="c11-revision-", dir="/tmp") as tmp:
        folder = Path(tmp) / "captures"
        revision.run(plan, folder, run_id, 8 if validate else 4, validate=validate)
        rows = revision.collect(plan, folder, validate=validate)
    if validate:
        ref = {k: rows[0][k] for k in ("plan_sha256", "binary", "host", "commit", "driver",
                                       "validation", "parity", "parity_ref")}
        (out / "checked.json").write_text(json.dumps(dict(ref, run_id=run_id)) + "\n")
        print("C11: validated original and revised files on both routes; no rate")
    else:
        (out / "pending.json").write_text(json.dumps(rows, indent=2) + "\n")
        print("C11: checked decoded timelines; pending same-pin validation and isolation check")


if __name__ == "__main__":
    main()
