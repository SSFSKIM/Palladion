import gzip
import json
from math import log10
from statistics import mean

import pytest

from perf.c11 import renderer_quality as study, renderer_transfer, suite


def test_the_moments_are_spread_out_and_blind():
    for name in study.shots():
        frames = suite.SHOTS[name][3]
        chosen = study.moments(name, frames)
        cuts = [k*(frames-1)//study.PER_SHOT for k in range(study.PER_SHOT+1)]
        assert all(a <= i < b for a, i, b in zip(cuts[:-1], chosen, cuts[1:], strict=True)), name
    assert study.moments("a", 600) != study.moments("b", 600)
    assert not {n for n in study.shots() if renderer_transfer.group(n) not in ("tuned", "untouched", "examples")}


def of(mse, over, worst):
    return dict(mse=mse, worst=worst, over=over, at=0, step_mse=4*mse, step_worst=worst, step_over=over, delta_e=1.)


def test_errors_are_pooled_over_pixels_not_averaged_in_decibels():
    rows = [dict(frame=i, height=1080, passes=dict(tier0=of(m, 0, 9.), coverage2d=of(1., 2073, 3.))) for i, m in enumerate((.5, 7.5))]
    s = study.score([dict(shot="physics", rows=[*rows, dict(frame=9, height=1080, refused="pld-exact"), dict(rows[0], height=2160)])], 1080)["untouched"]
    assert s["moments"] == 2 and s["better"] == 1
    assert s["tier0"]["psnr"] == pytest.approx(10*log10(255**2/4)) and s["tier0"]["step_rms"] == pytest.approx(4)
    assert "luma" not in s["tier0"]
    for r in rows:
        r["passes"]["tier0"]["file"] = [1., 2., 9.]
    s = study.score([dict(shot="physics", rows=rows)], 1080)["untouched"]
    assert s["tier0"]["luma"] == pytest.approx(10*log10(255**2)) and s["tier0"]["luma_step_rms"] == 3
    assert s["coverage2d"]["over_ppm"] == pytest.approx(1000, rel=.001) and s["coverage2d"]["worst"] == 3


def test_a_file_is_compared_in_the_planes_it_holds():
    np = pytest.importorskip("numpy")
    rgb = np.zeros((4*8, 3), "f4")
    rgb[:] = 255, 0, 0
    p = study.planes(rgb, 8, 4)
    assert p.shape == (4*8*3//2,) and p[0] == pytest.approx(62.6, abs=.05)  # BT.709's red in limited range
    assert p[32] == pytest.approx(102.3, abs=.05) and p[-1] == pytest.approx(240, abs=.05)
    rgb[:] = 255
    assert study.planes(rgb, 8, 4) == pytest.approx([235]*32+[128]*16, abs=.01)


RECORD = json.loads(gzip.decompress(study.RECORD.read_bytes()))
PAGE = study.RECORD.parent.joinpath("renderer-quality.md").read_text().replace("*", "")
TABLES = {"PSNR over all pixels": ("psnr", ".1f"), "pixels more than 8 codes": ("over_ppm", ".0f"), "the worst pixel": ("worst", ".1f"),
          "how the error changes": ("step_rms", ".3f"), "pixels where it changes": ("step_ppm", ".0f"),
          "finished file, luma": ("luma", ".1f"), "finished file, chroma": ("chroma", ".1f")}


@pytest.mark.parametrize("height,title", [(1080, "1080p"), (2160, "4K")])
def test_the_page_says_what_the_record_holds(height, title):
    assert [s["shot"] for s in RECORD] == study.shots() and not any("refused" in r for s in RECORD for r in s["rows"])
    groups = study.score(RECORD, height)
    assert all(g["better"] == g["shots"] for g in groups.values()) and {n: g["shots"] for n, g in groups.items()} == dict(tuned=4, untouched=15, examples=3)
    of_size = "\n".join(t for t in PAGE.split("\n\n") if t.startswith(f"| {title}"))
    for label, (key, form) in TABLES.items():
        line, = [line for line in of_size.splitlines() if line.startswith(f"| {label}")]
        for cell, g in zip(line.split("|")[2:], groups.values()):
            assert "{:{f}} → {:{f}}".format(*(g[p][key] for p in study.PASSES), f=form) in cell, (label, cell)


def test_what_the_page_says_of_single_pictures():
    pairs = [[r["passes"][p] for p in study.PASSES] for s in RECORD for r in s["rows"]]
    assert len(pairs) == 264 and all(new["mse"] < today["mse"] for today, new in pairs)
    assert sum(new["at"] == today["at"] for today, new in pairs) == 82
    worse = [new["worst"]-today["worst"] for today, new in pairs if new["worst"] > today["worst"]]
    assert len(worse) == 9 and round(max(worse), 1) == 4


def test_what_the_page_says_of_held_pictures():
    held = {s["shot"]: {p: [10*log10(255**2/v) for v in s["hold"]["luma"][p]] for p in study.PASSES} for s in RECORD if s["hold"]}
    gains = [h["tier0"][5]-h["tier0"][0] for h in held.values()]
    assert len(held) == 16 and all(len(set(h["coverage2d"])) == 1 for h in held.values())
    assert sum(1 <= round(g, 1) <= 2 for g in gains) == 11 and sorted(gains)[4] < .5
    assert min(h["coverage2d"][0]-h["tier0"][0] for h in held.values()) > -.025
    for name, title in (("area_scale", "tier0"), ("area_scale", "coverage2d"), ("tangent", "tier0"), ("tangent", "coverage2d")):
        shown = " | ".join(f"{held[name][title][i]:.1f}" for i in (0, 1, 3, 5, 39))
        assert f"| `{name}`, {study.PASSES[title].removesuffix(' one')} | {shown} |" in PAGE


def test_what_the_page_says_of_the_files():
    size = {s["shot"]: s["bytes"]["2160"] for s in RECORD}
    for h in map(str, study.HEIGHTS):
        new, today = (sum(s["bytes"][h][p] for s in RECORD) for p in ("coverage2d", "tier0"))
        assert round(1-new/today, 2) == .03
    def lost(name):
        rows = [r["passes"] for s in RECORD if s["shot"] == name for r in s["rows"] if r["height"] == 2160]
        return 10*log10(mean(r["coverage2d"]["file"][0] for r in rows)/mean(r["tier0"]["file"][0] for r in rows))
    losses = {n: lost(n) for n in size}
    assert set(sorted(losses, key=losses.get)[-2:]) == {"four_shapes", "area_scale"}
    assert [(round(losses[n], 1), round(1-size[n]["coverage2d"]/size[n]["tier0"], 2)) for n in ("four_shapes", "area_scale")] == [(1, .19), (1, .12)]
    assert min(size, key=lambda n: size[n]["coverage2d"]/size[n]["tier0"]) == "tangent" and round(losses["tangent"], 1) == .6
    assert abs(losses["raindrop"]) < .05
    # every shot that loses a quarter of a decibel saves a tenth of its file or more
    assert all(size[n]["coverage2d"] < .9*size[n]["tier0"] for n, loss in losses.items() if loss > .25)


def test_what_the_page_says_of_3d():
    found = json.loads(study.SOLIDS.read_text())
    assert set(found) == set(study.solids())
    for name, row in found.items():
        assert row["frames"] == suite.SHOTS[name][3]
        line, = [line for line in PAGE.splitlines() if line.startswith(f"| `{name}`,")]
        said = [f"{row['frames']:,}", *("{least_db} dB, {worst} code{s}".format(**row[h], s="s"*(row[h]["worst"] > 1)) for h in ("1080", "2160"))]
        assert [c.strip() for c in line.split("|")[2:-1]] == said
    assert "up to 16 codes" in PAGE and max(r[h]["worst"] for r in found.values() for h in ("1080", "2160")) == 16
