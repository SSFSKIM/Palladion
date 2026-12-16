"""The P2 populations: `ids(pop)` and `make(pop, case_id)` -> an SDK scene (the case's own
spelling, as its tests write it). Labels per the brief."""
from __future__ import annotations

import importlib.util
import json
import sys

from common import ROOT

LABEL = {
    "s14": "owner scene, SDK translation",
    "composed": "composed parity scene",
    "scenelist": "synthetic: scene-list golden (scenelist.json)",
    "owners_manim": "synthetic: scene-list golden (owners_manim.json, sampled from the owners' class mix)",
    "oracle": "synthetic: generated oracle",
    "grid": "synthetic: release-parity grid",
    "updater_calls": "synthetic: updater-calls golden",
    "authoring": "synthetic: authoring grid",
}
ORDER = list(LABEL)
ORACLE_SEEDS = int(__import__("os").environ.get("ADMIT_ORACLE_SEEDS", "50000"))


def _load(name, path):
    if name in sys.modules:
        return sys.modules[name]
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


def _s14():
    return _load("s14_scene", ROOT / "tests" / "parity" / "camera" / "s14" / "scene.py")


def _sl_cases(which):
    from palladion.timeline.tests import test_owners, test_scenelist
    return {c["name"]: c for c in (test_scenelist.RECORD if which == "scenelist" else test_owners.MANIM)["cases"]}


_ORACLE = {}


def _oracle():
    if not _ORACLE:
        sys.path.insert(0, str(ROOT / "tests" / "parity" / "oracle"))
        import adapter
        import grammar
        import shapes
        adapter.setup(str(ROOT / "python"), None)
        _ORACLE["adapter"], _ORACLE["grammar"] = adapter, grammar
        named = {c["id"]: c for c, _k, _ch in shapes.all_cases()}
        for line in (ROOT / "tests" / "parity" / "oracle" / "hand.jsonl").read_text().splitlines():
            if line.strip():
                c = json.loads(line)
                named[c["id"]] = c
        for g in sorted((ROOT / "tests" / "parity" / "oracle" / "goldens").glob("oracle_*.json")):
            c = json.loads(g.read_text())["case"]
            named["golden:" + g.stem] = c
        _ORACLE["named"] = named
    return _ORACLE


def ids(pop):
    if pop == "s14":
        return ["S14_P14Solve:full", "S14_P14Solve:cut"]
    if pop == "composed":
        import composed_palladion
        return sorted(composed_palladion.SCENES)
    if pop in ("scenelist", "owners_manim"):
        return list(_sl_cases(pop))
    if pop == "oracle":
        return list(_oracle()["named"]) + [f"v1-{s}" for s in range(1, ORACLE_SEEDS + 1)]
    if pop == "grid":
        from palladion.animation.tests import release_grid
        rp = release_grid.grid()
        return [f"{stem}/{i}" for stem in rp.STEMS for i, _ in enumerate(rp.cases(stem))]
    if pop == "updater_calls":
        from palladion.animation.tests.test_schedule_golden import BUILDS
        return [n for n, _b, _w in BUILDS]
    if pop == "authoring":
        sys.path.insert(0, str(ROOT / "tests" / "parity" / "authoring"))
        import authoring_cells
        import recipe
        return [f"{c} x {k}" for c in authoring_cells.CLASSES for k in recipe.KINDS]
    raise KeyError(pop)


def writable(pop, cid):
    """None, or why the case has no SDK spelling (counted apart, not as a refusal)."""
    if pop in ("scenelist", "owners_manim"):
        from palladion.timeline.tests.test_owners import _writable
        if not _writable(_sl_cases(pop)[cid]):
            return "no SDK spelling: a Transform, a replacement with its flag off, or a step the script form does not write"
    return None


_GRID = {}


def make(pop, cid):
    if pop == "s14":
        return _s14().build(cut=cid.endswith(":cut"))
    if pop == "composed":
        import composed_palladion
        return composed_palladion.SCENES[cid]()
    if pop in ("scenelist", "owners_manim"):
        from palladion.timeline.tests.listdiff import scene_of
        return scene_of(_sl_cases(pop)[cid])
    if pop == "oracle":
        o = _oracle()
        case = o["named"][cid] if cid in o["named"] else o["grammar"].sample(int(cid[3:]))
        s, _ns, _clock = o["adapter"].spell(case)
        return s
    if pop == "grid":
        from palladion.animation.tests import release_grid
        if not _GRID:
            _GRID["rp"] = release_grid.grid()
        rp = _GRID["rp"]
        stem, i = cid.split("/")
        key = ("cases", stem)
        if key not in _GRID:
            _GRID[key] = list(rp.cases(stem))
        s, _objs = release_grid.build_scene(rp, _GRID[key][int(i)])
        return s
    if pop == "updater_calls":
        from palladion.animation.tests.test_schedule_golden import BUILDS
        return dict((n, b) for n, b, _w in BUILDS)[cid]()
    if pop == "authoring":
        import authoring_cells
        name, kind = cid.split(" x ", 1)
        return authoring_cells.scene_for(name, kind)
    raise KeyError(pop)
