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
    names = {g: {n for n in RECORD["master-1080p"] if study.group(n) == g and n != "raindrop"} for g in study.GROUPS}
    assert {g: len(n) for g, n in names.items()} == {"tuned": 4, "untouched": 14, "3D and mixed": 5, "examples": 16, "held out": 4}
    assert names["tuned"] == set(study.TUNED) and names["held out"] == {"unit_circle", "experiment", "formula", "discs"}


def test_a_lead_needs_every_pair_of_blocks_to_be_called_slower():
    rows = [row("physics", p, t, b, w) for p, walls in dict(today=(2., 3.), default=(2.5, 4.)).items() for t in study.TURNS for b, w in enumerate(walls)]
    shots = study.pack([dict(rows=rows)])["p"]
    s = study.score(shots, "again")["untouched"]
    assert s["lead"] == pytest.approx(dict(today=1, default=2.5/3.25)) and not any(s["slower"].values())
    shots["physics"]["seconds"]["default"]["again"] = [3.5, 4.]
    assert study.score(shots, "again")["untouched"]["slower"]["default"] == ["physics"]
    with pytest.raises(ValueError, match="uneven"):
        study.pack([dict(rows=rows[:-1])])


@pytest.mark.parametrize("turn,heading", [("again", "## Later videos"), ("first", "## A daemon's first video")])
def test_the_page_says_what_the_record_holds(turn, heading):
    section = PAGE.split(heading)[1].split("\n## ")[0].replace("*", "").lower()
    sizes = [study.score(RECORD[p], turn) for p in ("master-1080p", "master-4k")]
    for name in (*study.GROUPS, study.RAINDROP):
        cells = [str(sizes[0][name]["shots"])]
        for s in (s[name] for s in sizes):
            cells += [f"{s['seconds'][p]:.1f}" for p in study.RENDERERS] + [f"{s[k]['default']:.1f}×" for k in ("lead", "median")]
            assert not s["slower"]["default"]
        assert f"| {name.lower()} | {' | '.join(cells)} |" in section, (name, cells)
