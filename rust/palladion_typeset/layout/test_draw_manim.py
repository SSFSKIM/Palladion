"""The second registration's population and draws on a synthetic reference set (no owner
data): what enters the population, its order, the exclusion and the identity."""
import hashlib
import json
import os
import random
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import draw_manim as dm  # noqa: E402

DOC = "\\documentclass{standalone}\n\\usepackage[english]{babel}\n\\usepackage{amsmath}\n%s\\begin{document}\n%s\\end{document}\n"


def cache(ref, video, name, body, svg=True, env="align*", extra=""):
    d = ref / video / "source/media/Tex"
    d.mkdir(parents=True, exist_ok=True)
    (d / f"{name}.tex").write_text(DOC % (extra, f"\\begin{{{env}}}\n{body}\n\\end{{{env}}}\n"))
    if svg:
        (d / f"{name}.svg").write_text("<svg/>")
    return str(d / f"{name}.tex")


def g(gid, inner):
    return f"\\special{{dvisvgm:raw <g id='{gid}'>}}{inner}\\special{{dvisvgm:raw </g>}}"


def test_the_population_is_s2s(tmp_path):
    ref = tmp_path / "ref"
    # the string is the body without dvisvgm's group specials; groups are byte ranges in it
    cache(ref, "v1", "a", g("unique000", "é=") + " " + g("unique001", "x^2"))
    cache(ref, "v1", "b", "y", svg=False)  # no .svg: not a pair
    cache(ref, "v1", "c", "z", env="equation")  # not a MathTex body
    cache(ref, "v2", "d", "w   +  1", extra="\\usepackage{mhchem}\n")  # normalised to "w + 1"
    cache(ref, "v1", "e", "w + 1")  # the same string, a smaller path: it represents it
    cache(ref, "v2", "f", "q")  # did not compile in S2's coverage run
    ok = {"é= x^2", "y", "z", "w + 1"}
    pop = dm.population(str(ref), ok)
    assert sorted(r["tex"] for r in pop) == ["w + 1", "é= x^2"]
    assert [r["tex"] for r in pop] == sorted((r["tex"] for r in pop), key=lambda t: hashlib.sha256(t.encode()).hexdigest())
    a = next(r for r in pop if r["tex"] == "é= x^2")
    assert a["groups"] == [("unique000", 0, 3), ("unique001", 4, 7)] and a["pre"] == ["babel", "amsmath"]
    w = next(r for r in pop if r["tex"] == "w + 1")
    assert w["rep"].endswith(os.path.join("v1", "source/media/Tex/e.tex"))
    # pairs restricted to some videos (the strict reading S2 did not apply)
    assert [r["tex"] for r in dm.population(str(ref), ok, {"v2"})] == ["w   +  1"]


def test_the_holdout_excludes_the_drawn_strings(tmp_path):
    pop = [{"tex": f"s{i}", "rep": "", "groups": [], "pre": []} for i in range(1000)]
    s2 = dm.draw(pop, dm.S2_SEED)
    assert s2 == random.Random(dm.S2_SEED).sample(pop, 200)
    hold = dm.draw(pop, dm.HOLDOUT_SEED, exclude=s2)
    assert len(hold) == 200 and not {r["tex"] for r in hold} & {r["tex"] for r in s2}
    assert hold == random.Random(dm.HOLDOUT_SEED).sample([r for r in pop if r not in s2], 200)
    assert dm.identity(hold) == hashlib.sha256("\n".join(sorted(r["tex"] for r in hold)).encode()).hexdigest()
    assert dm.same_draw(s2, json.loads(json.dumps(s2))) and not dm.same_draw(s2, hold)


def test_the_k3d_holdout_excludes_both_draws(monkeypatch):
    pop = [{"tex": f"s{i}", "rep": "", "groups": [], "pre": []} for i in range(1000)]
    s2 = dm.draw(pop, dm.S2_SEED)
    first = dm.draw(pop, dm.HOLDOUT_SEED, exclude=s2)
    monkeypatch.setattr(dm, "HOLDOUT_IDENTITY", dm.identity(first))
    hold, pool = dm.k3d_holdout(pop, s2)
    assert pool == 600 and len(hold) == 200
    assert not {r["tex"] for r in hold} & ({r["tex"] for r in s2} | {r["tex"] for r in first})
    gone = s2 + first
    assert hold == random.Random(dm.K3D_SEED).sample([r for r in pop if r not in gone], 200)
    # a population that does not redraw FD15's holdout to its identity draws nothing
    monkeypatch.setattr(dm, "HOLDOUT_IDENTITY", "0" * 64)
    with pytest.raises(SystemExit):
        dm.k3d_holdout(pop, s2)


def test_the_k3e_holdout_excludes_the_600(monkeypatch):
    pop = [{"tex": f"s{i}", "rep": "", "groups": [], "pre": []} for i in range(2000)]
    s2 = dm.draw(pop, dm.S2_SEED)
    first = dm.draw(pop, dm.HOLDOUT_SEED, exclude=s2)
    second = dm.draw(pop, dm.K3D_SEED, exclude=s2 + first)
    monkeypatch.setattr(dm, "HOLDOUT_IDENTITY", dm.identity(first))
    monkeypatch.setattr(dm, "K3D_IDENTITY", dm.identity(second))
    hold, pool, gone = dm.k3e_holdout(pop, s2)
    assert pool == 1400 and len(hold) == 1000 and len(gone) == 600
    assert not {r["tex"] for r in hold} & gone
    assert hold == random.Random(dm.K3E_SEED).sample([r for r in pop if r not in s2 + first + second], 1000)
    # either earlier holdout failing to redraw to its identity draws nothing
    for name in ("HOLDOUT_IDENTITY", "K3D_IDENTITY"):
        with monkeypatch.context() as m:
            m.setattr(dm, name, "0" * 64)
            with pytest.raises(SystemExit, match="redraw"):
                dm.k3e_holdout(pop, s2)


def test_without_the_owner_data_it_skips_loudly(tmp_path, monkeypatch, capsys):
    monkeypatch.setattr(dm, "REF", str(tmp_path / "nowhere"))
    with pytest.raises(SystemExit) as e:
        dm.main(["check"])
    assert e.value.code == dm.SKIPPED and "SKIPPED" in capsys.readouterr().err


def test_a_draw_is_written_once(tmp_path):
    path = str(tmp_path / "k3/holdout/sample.json")
    dm.write_once(path, "1")
    with pytest.raises(FileExistsError):
        dm.write_once(path, "2")
    assert open(path).read() == "1" and os.stat(os.path.dirname(path)).st_mode & 0o777 == 0o700
