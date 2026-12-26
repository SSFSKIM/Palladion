"""`Scene.claim`, `source=` and `unit=` (root H5): what the package holds of each, and what is refused at the author's line."""

from __future__ import annotations

import re
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.ir import schema_fb as fb
from palladion.ir.container import read
from palladion.ir.diagnostics import DiagnosticError

USGS = P.Source("USGS Earthquake Catalog", version="read 2026-12-01", address="https://earthquake.usgs.gov", licence="public domain")


def quakes(**how) -> P.Rows:
    return P.Rows(place=np.zeros((3, 3)), depth=np.arange(3.), magnitude=np.arange(3.), **how)


def held(s: P.Scene) -> list[dict]:
    """The claims of its wire, each by what it says, what shows it by type name and column."""
    comp = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir).Composition()
    out = []
    for c in map(comp.Claims, range(comp.ClaimsLength())):
        d = {k: v.decode() for k in ("Says", "Model", "Holds", "Leaves", "Value", "Unit", "Checked") if (v := getattr(c, k)())}
        d["Sources"] = [c.Sources(k).Name().decode() for k in range(c.SourcesLength())]
        d["Changed"] = [c.Changed(k).decode() for k in range(c.ChangedLength())]
        d["Names"] = [a.Name().decode() for a in map(c.About, range(c.AboutLength())) if a.Name()]
        d["About"] = [(comp.Nodes(a.Node()).TypeName().decode(), None if a.Column() == 0xFFFFFFFF else a.Column())
                      for a in map(c.About, range(c.AboutLength()))]
        out.append({k: v for k, v in d.items() if v} | {"Grounds": c.Grounds()})
        assert c.Provenance().File().decode().endswith("test_claims.py") and c.Provenance().Line() > 0
    return out


def test_a_sentence_with_its_grounds_and_what_shows_it() -> None:
    s, ball, rows = P.Scene(), P.Circle(), quakes()
    s.claim("The oval is here tonight.", "computed", model="T96", valid_for=".5 to 10 nPa", outside="below .5 nPa", about=ball,
            value=2.5, unit="km", checked="to 1 %", changed="height x 2.5")
    s.claim("They lie this deep.", "measured", source=[USGS, "a paper"], about=[ball, rows["depth"]], changed=["a", "b"])
    s.claim("Water.", "left out")
    s.add(P.Copies(P.Dot3D(), rows), ball)
    s.wait(1)
    G = fb.Grounds
    assert held(s) == [
        {"Says": "The oval is here tonight.", "Model": "T96", "Holds": ".5 to 10 nPa", "Leaves": "below .5 nPa", "Value": "2.5", "Unit": "km",
         "Checked": "to 1 %", "Changed": ["height x 2.5"], "About": [("Circle", None)], "Names": ["ball"], "Grounds": G.Computed},
        {"Says": "They lie this deep.", "Sources": ["USGS Earthquake Catalog", "a paper"], "Changed": ["a", "b"],
         "About": [("Circle", None), ("Table", 1)], "Names": ["ball", "rows"], "Grounds": G.Measured},
        {"Says": "Water.", "Grounds": G.LeftOut}]
    assert held(s) == held(s)  # a second wire of the scene has them once too


def test_numbers_are_kept_as_given_and_a_thing_has_the_scripts_name_for_it() -> None:
    s = P.Scene()
    s.dot = P.Dot()
    for value in (6371008.8, 5.0, np.int64(5), np.float32(.1), 3):
        s.claim("It is so large.", "staged", about=[P.Dot(), s.dot], value=value)
    rows = quakes()
    s.claim("They lie this deep.", "staged", about=rows["depth"])
    assert [c.value for c, _ in s._claims] == ["6371008.8", "5", "5", "0.1", "3", ""]
    assert [[name for *_, name in about] for _, about in s._claims] == [["", "s.dot"]]*5 + [["rows"]]


def test_equal_samples_of_two_sources_have_both() -> None:
    s = P.Scene()
    for name in ("one flat line", "another"):
        s.add(P.Dot().shift((X.sampled(X.SampledTable(0, 1, [7, 7], source=name), X.time()), 0, 0)))
    s.wait(1)
    assert sorted(k["Sources"] for k in held(s)) == [["another"], ["one flat line"]]


def test_a_group_is_what_it_holds() -> None:
    s, lines = P.Scene(), P.VGroup(P.Line(), P.VGroup(P.Circle(), P.Square()))
    s.claim("They lie here.", "staged", about=lines)
    s.add(lines)
    s.wait(1)
    assert held(s)[0]["About"] == [("Line", None), ("Circle", None), ("Square", None)]


def test_data_and_pictures_say_where_they_are_from() -> None:
    s = P.Scene()
    red = np.full((2, 2, 3), 255, np.uint8)
    paint = P.ImagePaint(red, source="NASA")
    curve = X.SampledTable(0, 1, [0, 1], source="Scripps", unit="ppm")
    s.add(P.Copies(P.Dot3D(), quakes(source=USGS, unit=dict(depth="km"))), P.Copies(P.Dot3D(), quakes(source="all of it")),
          P.Square(fill_color=paint, fill_opacity=1), P.Circle(fill_color=paint, fill_opacity=1),
          P.Sphere(color=P.ImagePaint(red, source="NASA")), P.ImageMobject(red, source="ESA"),
          P.Dot().shift((X.sampled(curve, X.time()), 0, 0)))
    s.wait(1)
    got = held(s)
    assert {k["Grounds"] for k in got} == {fb.Grounds.NotSaid}
    name = "USGS Earthquake Catalog"
    assert sorted((k["Sources"], k.get("Unit", ""), k["About"]) for k in got) == sorted([
        ([name], "km", [("Table", 1)]), ([name], "", [("Table", 0), ("Table", 2)]), (["all of it"], "", [("Table", None)]),
        (["NASA"], "", [("FillImage", None), ("FillImage", None), ("ImagePaint", None)]), (["ESA"], "", [("ImagePaint", None)]),
        (["Scripps"], "ppm", [("Dot", None)])])


def test_a_field_says_where_its_numbers_are_from_and_a_column_of_it_shows_a_claim() -> None:
    s, own, air = P.Scene(), dict(y=(0, 1), x=(0, 1)), dict(heat=np.zeros((2, 3, 4)), use=np.zeros((2, 3, 4), int), velocity=np.zeros((2, 3, 4, 2)))
    relief = P.Field(np.zeros((3, 4)), source=USGS, unit="m", **own)
    gas = P.Field.from_samples(1, air, smooth=dict(use=False), source="a run", unit=dict(heat="K"), **own)
    alone = P.Field(np.zeros((3, 4)), unit=dict(value="K"), **own)
    sky = P.Field([[P.RED, P.BLUE]], source="ESA", y=[0], x=(0, 1))
    s.claim("So hot it is.", "computed", model="Navier-Stokes", about=gas["heat"])
    s.claim("Land lies here.", "measured", about=[relief, relief["value"]])
    for k, f in enumerate((relief, relief.copy(), alone)):
        s.add(P.Dot([k, f(P.time(), 0), 0]))
    s.add(P.Dot([0, gas.live["heat"](0, 0), 0]), P.Dot(color=sky(P.time(), 0)))
    s.wait(1)
    name = "USGS Earthquake Catalog"
    got = [(k.get("Says", ""), k.get("Sources", []), k.get("Unit", ""), k["About"], k.get("Names", [])) for k in held(s)]
    assert got[:2] == [("So hot it is.", [], "", [("Field", 0)], ["gas"]), ("Land lies here.", [], "", [("Field", None), ("Field", 0)], ["relief"]*2)]
    assert sorted(got[2:]) == sorted([
        ("", [name], "m", [("Field", None)]*2, []), ("", ["a run"], "K", [("Field", 0)], []), ("", ["a run"], "", [("Field", 1), ("Field", 2)], []),
        ("", [], "K", [("Field", 0)], []), ("", ["ESA"], "", [("Field", None)], [])])


def test_the_sources_for_a_films_credits_each_once() -> None:
    s, mine, sky = P.Scene(), P.Source("a table of mine"), P.Source("a list of stars", version="5")
    quakes(source=mine)
    s.claim("It is so.", "measured", source=[sky, mine, "a paper"])
    assert s.sources()[-3:] == [mine, sky, P.Source("a paper")]


@pytest.mark.parametrize("said, why", [
    (lambda s: s.claim("It is so.", "measurement"), "did you mean 'measured'"),
    (lambda s: s.claim("It is so.", "guess"), "'measured', 'computed', 'interpolated', 'staged', 'not established', 'left out'"),
    (lambda s: s.claim("", "staged"), "sentence"),
    (lambda s: s.claim("It is so.", "staged", about="the ball"), "what shows it"),
    (lambda s: s.claim("It is so.", "staged", source=3), "P.Source"),
    (lambda s: s.claim("It is so.", "staged", changed=[None, ["x"]]), "is words"),
    (lambda s: quakes(unit="km"), "say which, unit=dict(depth='km')"),
    (lambda s: quakes(unit=dict(depht="km")), "did you mean 'depth'"),
    (lambda s: P.Field(dict(heat=[1, 2], wet=[1, 2]), x=(0, 1), unit="K"), "of one column, and there are heat, wet: say which, unit=dict(heat='K')"),
    (lambda s: P.Field([1, 2], x=(0, 1), unit=dict(heat="K")), "names 'heat', which is no column: they are value"),
    (lambda s: quakes()["depht"], "no column 'depht'"),
])
def test_what_cannot_be_read_is_refused(said, why: str) -> None:
    with pytest.raises((TypeError, ValueError, DiagnosticError), match=re.escape(why)):
        said(P.Scene())


def test_the_package_is_the_same_one_with_claims_and_without(pld_ir, tmp_path) -> None:  # noqa: F811
    """So no frame is drawn again for a sentence: every frame's key is of what the package's hash covers."""
    def built(name: str, *says: str, **how) -> bytes:
        s, ball = P.Scene(), P.Circle(fill_color=P.ImagePaint(np.zeros((2, 2, 3), np.uint8), **how), fill_opacity=1)
        for line in says:
            s.claim(line, "computed", model="T96", about=ball, changed="its size")
        s.add(P.Copies(P.Dot3D(), quakes(**how)))
        s.play(P.FadeIn(ball))
        (tmp_path / f"{name}.wire").write_bytes(s.to_wire())
        subprocess.run([pld_ir, "build", str(tmp_path / f"{name}.wire"), "-o", str(tmp_path / f"{name}.pldn")], check=True)
        return (tmp_path / f"{name}.pldn").read_bytes()

    bare, one = built("bare"), built("one", "It is here.", source="ESA")
    other = built("other", "It is there, tonight.", "And so.", source=USGS)
    hashed = slice(48, 80)  # the container's header: the package's hash
    assert bare[hashed] == one[hashed] == other[hashed] != bytes(32)
    assert b"It is there, tonight." in other and other != one
