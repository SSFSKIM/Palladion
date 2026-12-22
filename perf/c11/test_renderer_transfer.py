import gzip
import json
from pathlib import Path

import pytest

from perf.c11 import renderer_transfer as study

RECORD = json.loads(gzip.decompress(study.RECORD.read_bytes()))
PAGE = study.RECORD.parent.joinpath("renderer-transfer.md").read_text()


def row(name, path, turn, block, wall):
    return dict(package=name, preset="p", path=path, turn=turn, block=block, wall=wall, frames=10, drawn=9)


def test_the_groups_are_the_ones_fixed_beforehand():
    names = {g: {n for n in RECORD["master-1080p"] if study.group(n) == g} for g in study.GROUPS}
    assert {g: len(n) for g, n in names.items()} == {"tuned": 4, "untouched": 14, "3D and mixed": 5, "examples": 16, "held out": 4}
    assert names["tuned"] == set(study.TUNED) and names["held out"] == {"unit_circle", "experiment", "formula", "discs"}


def test_a_lead_needs_every_pair_of_blocks_to_be_called_slower():
    rows = [row("physics", p, t, b, w) for p, walls in dict(present=(2., 3.), loop=(1., 1.), n5=(2.5, 4.)).items() for t in study.TURNS for b, w in enumerate(walls)]
    shots = study.pack([dict(rows=rows)])["p"]
    s = study.score(shots, "again")["untouched"]
    assert s["lead"] == pytest.approx(dict(present=1, loop=2.5, n5=2.5/3.25)) and not any(s["slower"].values())
    shots["physics"]["seconds"]["n5"]["again"] = [3.5, 4.]
    assert study.score(shots, "again")["untouched"]["slower"]["n5"] == ["physics"]
    with pytest.raises(ValueError, match="uneven"):
        study.pack([dict(rows=rows[:-1])])


@pytest.mark.parametrize("preset,turn,columns", [("master-1080p", "again", ("present", "loop", "n5")), ("master-1080p", "first", ("present", "n5")),
                                                 ("master-4k", "again", ("present", "loop", "n5"))])
def test_the_page_says_what_the_record_holds(preset, turn, columns):
    for name, s in study.score(RECORD[preset], turn).items():
        cells = [f"{s['seconds'][p]:.1f}" for p in columns] + [f"{s[k]['n5']:.1f}×" for k in ("lead", "median")]
        shown = [line.replace("*", "") for line in PAGE.splitlines() if line.replace("*", "").lower().startswith(f"| {name.lower()} |")]
        assert any(" | ".join(cells) in line for line in shown), (name, cells)
