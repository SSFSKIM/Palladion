"""Audit family reads over the scene-list corpus and account for every case.

Run with LENS_AUDIT_DIR set. Compare the wire to Manim's recorded lists
where they hold the order. A model fallback is tallied separately: comparing
the default presence arm with MODEL would compare the model to itself.
"""

from collections import Counter
import json

from palladion.timeline.tests.lens_audit import record


def census():
    from palladion.timeline import presence
    from palladion.timeline.tests import listdiff

    real = presence.PresenceMixin.presence
    verdicts = []

    def spy(self):
        real(self)
        verdicts.append(self.model_verdicts)

    refused, stopped, sources, differences = Counter(), Counter(), Counter(), Counter()
    cases = listdiff.cases()
    decided = 0
    presence.PresenceMixin.presence = spy
    try:
        for case in cases.values():
            verdicts.clear()
            try:
                scene = listdiff.scene_of(case)
                wire = scene.to_wire()
            except Exception as exc:  # noqa: BLE001 - census includes every refusal
                name = type(exc).__name__
                code = getattr(exc, "code", None) or getattr(exc, "guard", None) or getattr(exc, "kind", None)
                refused[f"{name}.{code}" if code else name] += 1
                continue
            verdict, = verdicts
            if verdict.stop:
                stopped[verdict.fact or verdict.stop] += 1
                continue
            decided += 1
            origins = []
            rows = listdiff.compare(case, scene, wire, sources=origins)
            sources.update(origins)
            for origin, (_, _, _, want, got) in zip(origins, rows, strict=True):
                if want != got:
                    differences[origin] += 1
    finally:
        presence.PresenceMixin.presence = real
    assert len(cases) == decided + refused.total() + stopped.total()
    return dict(cases=len(cases), refused=refused, stopped=stopped, decided=decided,
                boundaries=sources, different=differences)


if __name__ == "__main__":
    record.install()
    record.watch_lines()
    print(json.dumps(census(), indent=2))
