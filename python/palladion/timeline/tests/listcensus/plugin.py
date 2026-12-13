"""The census's pytest plugin (`-p palladion.timeline.tests.listcensus.plugin`, C3 AD17 stage A):
every default compile a run makes is compiled again on the model's arm; where the model
decides the scene and the two wires differ, both wires and the model's steps are saved under
$CENSUS_DIR for `read.py`. One line per compile goes to $CENSUS_DIR/counts.jsonl: its time,
the model's share of it, the model's stop, and the native shapes the timeline holds
(narration, anchors, cues). The second compile breaks the suite's tests that count
compiles; the census reads its files, not the run's verdict."""
import hashlib, json, os, sys, traceback
from pathlib import Path

OUT = Path(os.environ["CENSUS_DIR"])
OUT.mkdir(parents=True, exist_ok=True)
_busy = [False]


def _native(root) -> dict:
    from palladion.timeline.animation import played
    from palladion.narration.narration import Narration
    tags = set()
    stack = [root]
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
    from palladion.timeline.tests import arms as A

    import time
    from palladion.timeline import listpresence as LP

    real_wire = C.wire
    real_presence = PR.PresenceMixin.presence
    real_verdicts = LP.verdicts
    grab = {}
    clock = {"verdicts": 0.0}

    def verdicts(compiler, *args, **kwargs):  # `on_lists` passes its watcher
        t = time.perf_counter()
        try:
            return real_verdicts(compiler, *args, **kwargs)
        finally:
            clock["verdicts"] += time.perf_counter() - t

    LP.verdicts = verdicts

    def presence(self):
        real_presence(self)
        if getattr(self, "arm", None) is A.MODEL:
            v = self.model_verdicts
            idx = {id(iv): i for i, iv in enumerate(self.core.intervals())}
            grab["steps"] = None if v is None or v.stop else [
                {"kind": s.kind, "iv": idx.get(id(self.intervals[id(s.item)])), "edge": s.edge,
                 "classes": sorted({type(x).__name__ for x in s.play}) or [type(s.item).__name__],
                 "drawn": [n.key for n in s.drawn]} for s in v.steps]
            grab["stop"] = None if v is None else v.stop
            grab["authored_z"] = {}  # each keyed top node's authored z_index, where a constant
            for n in self.core.root.children:
                z = n.base("z_index")
                z = getattr(z, "value", z)
                if n.key and isinstance(z, (int, float)):
                    grab["authored_z"][n.key] = float(z)
            grab["native"] = _native(self.root_item) if self.root_item is not None else []

    PR.PresenceMixin.presence = presence

    def wire(scene, arm=None):
        if arm is not None or _busy[0]:
            return real_wire(scene, arm)
        clock["verdicts"] = 0.0
        t = time.perf_counter()
        out = real_wire(scene, arm)
        total, model_s = time.perf_counter() - t, clock["verdicts"]
        _busy[0] = True
        rec = {"test": os.environ.get("PYTEST_CURRENT_TEST", "?").split(" ")[0], "seconds": total,
               "model_seconds": model_s, "bytes": len(out)}
        try:
            grab.clear()
            model = real_wire(scene, A.MODEL)
            rec.update(stop=grab.get("stop"), native=grab.get("native"), same=model == out)
            if not rec["same"] and grab.get("steps") is not None:
                h = hashlib.sha256(out + model).hexdigest()[:20]
                (OUT / f"{h}.tree.wire").write_bytes(out)
                (OUT / f"{h}.model.wire").write_bytes(model)
                (OUT / f"{h}.json").write_text(json.dumps({**rec, "steps": grab["steps"],
                                                          "authored_z": grab.get("authored_z", {})}))
                rec["saved"] = h
        except Exception as e:  # noqa: BLE001
            rec["model_error"] = f"{type(e).__name__}: {str(e)[:200]}"
        finally:
            _busy[0] = False
        with open(OUT / "counts.jsonl", "a") as f:
            f.write(json.dumps(rec) + "\n")
        return out

    C.wire = wire
