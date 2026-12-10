"""Writes `outcomes.toml` from this checkout's observations (V10's tool; a lane flips one cell's
line by hand). A cell that stays a gap keeps its recorded owner and why; a new gap takes the
owner and why of the first cause below that its detail matches, else the class's owner from the
coverage table, and is read by V10 before it is committed.

    tools/env python3 tests/parity/authoring/record.py   (with this checkout's release build)
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE)]
import authoring_cells as cells  # noqa: E402
import authoring_grid as grid  # noqa: E402

CAUSES = [  # (text of the detail, owner, why)
    ("DaemonMeasure answers only ink_box", "K9", "the runner's default provider does not ask the daemon for structure"),
    ("cannot be revealed by proportion: it is a ParametricCurve", "V7", "a reveal by proportion of a plotted curve"),
    ("cannot be revealed by proportion", "V6", "a reveal by proportion of a typeset node or its glyphs"),
    ("dash after dash", "V5", "a reveal of a dashed path, dash after dash"),
    ("has members of their own", "V5", "a morph of one family into another"),
    ("no control points", "V5", "a morph whose source has no control points of its own"),
    ("is not known to be plain", "V4", "a scale-based animation of a class that overrides scale"),
    ("has no shape key", "V5", "shapes matched by key on a subject with none"),
    ("has no attribute '_local_points'", "V5", "GrowArrow of a subject that is not an arrow"),
    ("replaces Glyph", "V5", "a morph whose source is a glyph of a typeset node"),
    ("module 'palladion' has no attribute", None, "the class is not on trunk"),
    ("control: ", None, "the subject kind's control scene does not build"),
    (", control ", None, "builds with no effect where Manim's run of the cell changes what is drawn"),
]

HEADER = """\
# The authoring grid's record (C3 composite, V10; tests/parity/authoring/test_authoring.py reads it).
# A head that changes a cell's outcome edits that cell's line and nothing else in this directory, and lists it among other owners' files in its facts.
# A new cell, a new kind or class, or a change to what an outcome means is V10's alone.
#
# Each cell is "builds"; "no-op" (it builds and changes nothing, as the pinned release's own
# run of the cell changes nothing drawn; owned by no one); {refused = "<diagnostic code>"} (the
# SDK refuses at the author's line, naming its fix); or {gap = "<owning head or lane>", why =
# "...", saw = "<what the probe met>"}. In order, builds and no-op > refused > gap: a cell that
# falls below its line fails the test; one that rises above it fails it too, until its line is
# flipped in the same head. {manim = "<exception type>"} is a cell the pinned Manim 0.20.1 itself
# refuses (the golden goldens/v10_authoring.json, from generators/v10_authoring.py): set apart
# from that order, owned by no one, and not observed; only V10 records it, from that golden.
# Cells are one to a line with a blank line between, so two heads that flip neighbouring
# cells merge cleanly. Every cell is measured by a provider that answers structure; whether the
# runner's default provider does is the two lines below, and no cell depends on them. Until
# "selects a part of an equation" reads "builds", every cell whose subject is a part or a number
# fails at the author's line in an author's run; until "selects a letter of a text" does, every
# cell whose subject is a letter does.
"""


def toml_str(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def line(kind: str, rec: dict) -> str:
    key = kind if kind.replace("_", "").isalnum() or kind.startswith('"') else toml_str(kind)
    if rec["outcome"] == "manim":
        return f"{key} = {{manim = {toml_str(rec['manim'])}}}"
    if rec["outcome"] in ("builds", "no-op"):
        return f'{key} = "{rec["outcome"]}"'
    if rec["outcome"] == "refused":
        return f"{key} = {{refused = {toml_str(rec['code'])}}}"
    return f"{key} = {{gap = {toml_str(rec['owner'])}, why = {toml_str(rec['why'])}, saw = {toml_str(rec['saw'])}}}"


def gap_owned(key: str, got: dict, old: dict, default_owner: str) -> dict:
    """The cell's observation, a gap given its recorded owner and why, else those of its cause."""
    g = dict(got[key])
    if g["outcome"] == "gap":
        prev = old.get(key, {})
        if prev.get("outcome") == "gap":
            g["owner"], g["why"] = prev["owner"], prev["why"]
        else:
            g["owner"], g["why"] = default_owner, re.sub(r"\S*/\S*\.py:\d+:? ?", "<line> ", g["detail"]).replace("<line> )", "<line>)")[:120]
            for text, o, w in CAUSES:
                if text in g["detail"]:
                    g["owner"], g["why"] = o or default_owner, w
                    break
    return g


def main() -> None:
    pld_ir = str(HERE.parents[2] / "build" / "release" / "cpp" / "ir" / "pld-ir")
    got = grid.observe(pld_ir)
    got.update({key: {"outcome": "manim", "manim": t} for key, t in grid.manim_refuses().items()})
    old = grid.recorded() if grid.OUTCOMES.exists() else {}
    parts = [HEADER]
    parts.append(f"\n[{toml_str(grid.PROVIDER)}]\n")
    for what in grid.SELECTS:
        parts.append(line(toml_str(what), gap_owned(grid.cell_name(grid.PROVIDER, what), got, old, "K9")) + "\n\n")
    for name in sorted(cells.CLASSES):
        parts.append(f"\n[{name}]\n")
        for kind in sorted(cells.KINDS):
            key = grid.cell_name(name, kind)
            parts.append(line(kind, gap_owned(key, got, old, grid.class_owner(name))) + "\n\n")
    grid.OUTCOMES.write_text("".join(parts).rstrip("\n") + "\n")
    print(f"recorded {len(got)} cells: " + ", ".join(
        f"{o} {sum(1 for g in got.values() if g['outcome'] == o)}" for o in grid.RANK))


if __name__ == "__main__":
    main()
