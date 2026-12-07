"""The LuaLaTeX comparison's terms and score on synthetic measures (no owner data, no TeX)."""
import os
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import score_lualatex as sl  # noqa: E402

# the library's tree of `ab, x^2 \\ c & d`: (parent, start, end, kind), pre-order
SYNTAX = [
    [-1, 0, 19, "ScopeRoot"],
    [0, 0, 3, "ItemText"], [1, 0, 2, "TokenWord"], [2, 0, 1, "Char"], [2, 1, 2, "Char"], [1, 2, 3, "TokenComma"],
    [0, 4, 7, "ItemAttachComponent"], [6, 4, 5, "ClauseArgument"], [6, 5, 6, "TokenCaret"], [6, 6, 7, "TokenWord"],
    [0, 8, 10, "ItemNewLine"],
    [0, 11, 12, "ItemText"], [11, 11, 12, "TokenWord"], [12, 11, 12, "Char"],
    [0, 13, 14, "TokenAmpersand"],
    [0, 15, 16, "ItemText"], [15, 15, 16, "TokenWord"], [16, 15, 16, "Char"],
]


def test_terms_are_s2s():
    # characters of a word, other tokens of a run, scripted atoms whole; no `&`, no `\\`
    assert sl.terms(SYNTAX) == [(0, 1), (1, 2), (2, 3), (4, 7), (11, 12), (15, 16)]


def item(x, adv, ink, s0, rule=False):
    return {"x": x, "adv": adv, "ink": ink, "s0": s0, "rule": rule}


def test_glyph_boxes_are_advance_by_ink_height():
    ours = {"box": [1.0, 0.7, 0.2], "items": [
        item(0.0, 0.5, [0.05, -0.2, 0.45, 0.7], 0),  # box x: 0..0.5, not the ink's 0.05..0.45
        item(0.5, 0.5, [0.55, 0.0, 0.95, 0.5], 1),
        item(0.0, None, [0.0, 0.2, 1.0, 0.25], 2, rule=True)]}
    lat = {"width": 10.0, "height": 7.0, "depth": 2.0, "items": [
        {"term": 0, "x0": 0.0, "y0": -2.0, "x1": 5.0, "y1": 7.0},
        {"term": 1, "x0": 5.0, "y0": 0.0, "x1": 10.0, "y1": 5.0},
        {"term": 2, "x0": 0.0, "y0": 2.0, "x1": 10.0, "y1": 2.5}]}
    r = sl.score_one(ours, [(0, 1), (1, 2), (2, 3)], lat)
    assert r["passed"] and r["worst_em"] < 1e-9 and abs(r["sw"]) < 1e-9 and abs(r["sh"]) < 1e-9
    lat["items"][1]["x0"] += 2.0  # term 1 moves 0.1 em in LaTeX: its centre is 0.1 em off
    assert sl.score_one(ours, [(0, 1), (1, 2), (2, 3)], lat)["passed"]
    lat["width"] = 12.0
    lat["items"].pop()
    r = sl.score_one(ours, [(0, 1), (1, 2), (2, 3)], lat)
    assert r["reasons"] == ["width", "term-missing"] and r["missing"] == [2]


def test_instrumenting_marks_each_term():
    assert sl.instrument("ab=c", [(0, 1), (1, 2), (2, 3), (3, 4)]) == \
        r"\termattr=0 a\termattr=1 b\termattr=2 =\termattr=3 c"
    assert sl.instrument(r"\int\limits_0", [(0, 4), (4, 13)]) == r"\termattr=0 \int\limits_0"


def test_without_lualatex_it_skips_loudly(tmp_path, monkeypatch, capsys):
    monkeypatch.setattr(sl.shutil, "which", lambda _: None)
    with pytest.raises(SystemExit) as e:
        sl.main([str(tmp_path / "sample.jsonl"), "--bin", "/bin/true"])
    assert e.value.code == sl.SKIPPED and "SKIPPED" in capsys.readouterr().err
