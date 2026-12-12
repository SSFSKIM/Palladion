"""PROTOTYPE census plugin (`-p palladion.timeline.tests.solveproto_plugin`; c3/v3-solve-proto,
never a slot). For every default compile a run makes: the model's arm compiled as today, then
with the build's solve (`solve_proto`); one line per compile to $SOLVE_DIR/records.jsonl with
each side's stop (the model's, or the compile's refusal) and the model wire's digest."""
import hashlib, json, os, time
from pathlib import Path

OUT = Path(os.environ["SOLVE_DIR"])
OUT.mkdir(parents=True, exist_ok=True)
EXE = os.environ["PALLADION_PLD_IR"]
_busy = [False]


def _native(root) -> list:
    from palladion.timeline.animation import played
    from palladion.narration.narration import Narration
    tags, stack = set(), [root]
    while stack:
        it = played(stack.pop())
        if isinstance(it, Narration):
            tags.add("narration")
        if getattr(it, "_at", None) is not None or getattr(it, "_until", None) is not None:
            tags.add("anchored")
            if "Cue" in type(getattr(it, "_at", None)).__name__:
                tags.add("cue")
        stack.extend(getattr(it, "items", ()))
        stack.extend(getattr(it, "animations", ()))
    return sorted(tags)


def pytest_configure(config):
    import palladion.timeline.compile as C
    import palladion.timeline.presence as PR
    from palladion.timeline import solve_proto as SP
    from palladion.timeline.tests import arms as A

    real_wire, real_presence = C.wire, PR.PresenceMixin.presence
    grab = {}

    def presence(self):
        real_presence(self)
        if getattr(self, "arm", None) is A.MODEL:
            v = self.model_verdicts
            grab["stop"] = None if v is None else v.stop
            grab["native"] = _native(self.root_item) if self.root_item is not None else []

    PR.PresenceMixin.presence = presence

    def side(scene):
        grab.clear()
        try:
            w = real_wire(scene, A.MODEL)
            return {"stop": grab.get("stop"), "sha": hashlib.sha256(w).hexdigest()[:16]}
        except Exception as e:  # noqa: BLE001
            return {"stop": f"raised {type(e).__name__}: {str(e)[:300]}", "sha": None}

    def wire(scene, arm=None):
        if arm is not None or _busy[0]:
            return real_wire(scene, arm)
        out = real_wire(scene, arm)
        _busy[0] = True
        rec = {"test": os.environ.get("PYTEST_CURRENT_TEST", "?").split(" ")[0]}
        try:
            rec["today"] = side(scene)
            rec["native"] = grab.get("native")
            t = time.perf_counter()
            frames = SP.solved(scene, EXE)
            rec["solve_s"] = time.perf_counter() - t
            rec["solved"] = frames is not None
            if frames is not None:
                with SP.using(frames):
                    rec["proto"] = side(scene)
        except Exception as e:  # noqa: BLE001
            rec["error"] = f"{type(e).__name__}: {str(e)[:300]}"
        finally:
            _busy[0] = False
        with open(OUT / "records.jsonl", "a") as f:
            f.write(json.dumps(rec) + "\n")
        return out

    C.wire = wire
