import gzip
import json
from pathlib import Path
from statistics import mean

import pytest

from perf.c11 import renderer_transfer as study

RECORD = json.loads(gzip.decompress(study.RECORD.read_bytes()))
PAGE = study.RECORD.parent.joinpath("renderer-transfer.md").read_text()


def row(name, path, turn, block, wall):
    return dict(package=name, preset="p", path=path, turn=turn, block=block, wall=wall, frames=10, drawn=9, refused=0,
                renderer=study.DREW[path])


def test_the_groups_are_the_ones_fixed_beforehand():
    names = {g: {n for n in RECORD["master-1080p"] if study.group(n) == g and n != "raindrop"} for g in study.GROUPS}
    assert {g: len(n) for g, n in names.items()} == {"tuned": 4, "untouched": 14, "3D and mixed": 5, "examples": 16, "held out": 4}
    assert names["tuned"] == set(study.TUNED) and names["held out"] == {"unit_circle", "experiment", "formula", "discs"}


def test_a_renderer_is_slower_where_it_is_in_every_block():
    rows = [row("physics", p, t, b, w) for p, walls in dict(today=(2., 3.), default=(3.6, 2.9)).items() for t in study.TURNS for b, w in enumerate(walls)]
    shots = study.pack([dict(rows=rows)])["p"]
    s = study.score(shots, "again")["untouched"]
    assert s["lead"] == pytest.approx(dict(today=1, default=2.5/3.25)) and not any(s["slower"].values())
    shots["physics"]["seconds"]["default"]["again"] = [2.1, 3.1]
    assert study.score(shots, "again")["untouched"]["slower"]["default"] == ["physics"]
    with pytest.raises(ValueError, match="uneven"):
        study.pack([dict(rows=rows[:-1])])
    with pytest.raises(ValueError, match="default was drawn by present"):  # it fell back
        study.pack([dict(rows=[*rows[:-1], dict(rows[-1], renderer="present")])])


@pytest.mark.parametrize("turn,heading", [("again", "## Later videos"), ("first", "## A daemon's first video")])
def test_the_page_says_what_the_record_holds(turn, heading):
    section = PAGE.split(heading)[1].split("\n## ")[0].replace("*", "").lower()
    sizes = [study.score(RECORD[p], turn) for p in ("master-1080p", "master-4k")]
    for name in (*study.GROUPS, study.RAINDROP):
        cells = [str(sizes[0][name]["shots"])]
        for s in (s[name] for s in sizes):
            cells += [f"{s['seconds'][p]:.1f}" for p in study.RENDERERS] + [f"{s[k]['default']:.1f}×" for k in ("lead", "median")]
            assert s["slower"]["default"] == (["cube_shell"] if turn == "first" and name == "3D and mixed" else [])
        assert f"| {name.lower()} | {' | '.join(cells)} |" in section, (name, cells)


def test_the_slowest_by_frames_a_second_are_the_pages():
    said = " ".join(PAGE.split())
    rates = [{n: round(s["frames"]/mean(s["seconds"]["default"]["again"])) for n, s in RECORD[p].items()} for p in ("master-1080p", "master-4k")]
    order = [sorted(r, key=r.get)[:4] for r in rates]
    assert order[0][0] == order[1][0] == "raindrop" and "by far is `raindrop`: {} at 1080p and {} at 4K".format(*(r["raindrop"] for r in rates)) in said
    assert ("Next come `{0}` ({3}), `{1}` ({4}) and `{2}` ({5}) at 1080p, and `{6}` ({9}), `{7}` ({10}) and `{8}` ({11}) at 4K.".format(
        *(x for o, r in zip(order, rates) for x in (*o[1:], *(r[n] for n in o[1:]))))) in said
