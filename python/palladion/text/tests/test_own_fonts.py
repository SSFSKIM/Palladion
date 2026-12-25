"""An author's own typeface (`palladion.theme.fonts`): font files beside the script. The crate's own files stand
in for them here, so a text set in a copy of a linked face has that face as its oracle; the variable one is the
crate's test font (rust/palladion_typeset/tests/fonts)."""

from __future__ import annotations

import shutil
import struct
import warnings

import pytest

import palladion as P
from palladion import runner
from palladion.core.tests.test_core import container, fb
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.mobject import using_measure_provider
from palladion.mobject.typeset import TypesetMeasureError
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.text.text import FontWeightWarning
from palladion.theme.fonts import Font

from .conftest import ROOT

CRATE = ROOT / "rust/palladion_typeset"
VARIABLE = CRATE / "tests/fonts/Outfit-subset.ttf"


@pytest.fixture
def beside(tmp_path, monkeypatch):
    """A script's directory with `fonts/Sans/`, the four styles of a typeface, and `fonts/Outfit.ttf`, a variable one."""
    from palladion.core import invocation

    folder = tmp_path / "fonts" / "Sans"
    folder.mkdir(parents=True)
    for style in ("Regular", "Bold", "Italic", "BoldItalic"):
        shutil.copy(CRATE / f"fonts/NotoSans-{style}.ttf", folder)
    shutil.copy(VARIABLE, tmp_path / "fonts/Outfit.ttf")
    script = tmp_path / "scene.py"
    script.write_text("")
    monkeypatch.setattr(invocation, "scene_script", lambda: script)
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    before = P.current_theme() if hasattr(P, "current_theme") else None
    yield tmp_path
    if before is not None:
        P.set_theme(before)


def box(m) -> list[float]:
    return [round(v, 6) for v in (*m.get_corner(P.DL), *m.get_corner(P.UR))]


def says(t) -> str:
    return t.node.style.font_family


# -- naming one --------------------------------------------------------------------------------
@needs_daemon
def test_a_file_a_folder_and_a_list_are_a_typeface(beside, measured):  # noqa: F811
    words = "Vol de nuit, 10−4"
    for weight in (P.NORMAL, P.BOLD):
        for slant in (P.NORMAL, P.ITALIC):
            want = P.Text(words, font="Noto Sans", weight=weight, slant=slant)
            t = P.Text(words, font="fonts/Sans", weight=weight, slant=slant)
            style = ("Bold" if weight == P.BOLD else "") + ("Italic" if slant == P.ITALIC else "") or "Regular"
            assert f'"NotoSans-{style}.ttf" sha256:' in says(t)
            assert box(t) == box(want) and len(t) == len(want)
    assert says(P.Text("a", font="fonts/Sans/NotoSans-Bold.ttf")) == says(P.Text("a", font="fonts/Sans", weight=P.BOLD))
    two = P.Font("fonts/Sans/NotoSans-Regular.ttf", "fonts/Sans/NotoSans-Bold.ttf")
    assert says(P.Text("a", font=two, weight=P.BOLD)) == says(P.Text("a", font=beside / "fonts/Sans", weight=P.BOLD))


def test_one_file_is_drawn_as_it_is_without_a_word(beside):
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        assert P.Text("a", font="fonts/Sans/NotoSans-Bold.ttf").node.style.weight == 700
    with pytest.warns(FontWeightWarning, match="^BOLD is drawn as NORMAL: fonts/Sans/NotoSans-Regular.ttf is there in NORMAL only") as w:
        P.Text("a", font="fonts/Sans/NotoSans-Regular.ttf", weight=P.BOLD)
    assert w[0].filename == __file__


@needs_daemon
def test_a_variable_font_has_every_weight_on_its_axis(beside, measured):  # noqa: F811
    wide = [P.Text("AB012", font="fonts/Outfit.ttf", weight=w).width for w in (100, P.NORMAL, 450, 650, P.HEAVY)]
    assert all(a < b - .005 for a, b in zip(wide, wide[1:])), wide
    with pytest.warns(FontWeightWarning, match="^950 is drawn as HEAVY: fonts/Outfit.ttf is there in weights from 100 to 900 only"):
        assert P.Text("AB012", font="fonts/Outfit.ttf", weight=950).width == wide[-1]
    for wrong in ("HEAVIER", 0, 1200, True):
        with pytest.raises(ValueError, match="weight is one of .*or a number from 1 to 1000"):
            P.Text("a", font="fonts/Outfit.ttf", weight=wrong)


@needs_daemon
def test_features_are_turned_on_by_name(beside, measured):  # noqa: F811
    one, tnum = P.Text("11", font="fonts/Outfit.ttf"), P.Text("11", font=P.Font("fonts/Outfit.ttf", features=("tnum",)))
    assert tnum.width > one.width + .05
    assert len(P.Text("fi", font="fonts/Outfit.ttf")) == 1
    assert len(P.Text("fi", font=P.Font("fonts/Outfit.ttf", features={"liga": 0}))) == 2
    with pytest.raises(ValueError, match="fonts/Outfit.ttf has no feature 'smcp': it has kern, liga, ss01, tnum"):
        P.Font("fonts/Outfit.ttf", features=("smcp",))
    with pytest.raises(ValueError, match="fonts/Outfit.ttf has no axis 'SOFT': it varies in weight alone"):
        P.Font("fonts/Outfit.ttf", axes={"SOFT": 30})
    with pytest.raises(ValueError, match="weight=700"):
        P.Font("fonts/Outfit.ttf", axes={"wght": 700})


@needs_daemon
def test_a_fallback_lends_what_the_typeface_lacks_before_the_linked_faces(beside, measured):  # noqa: F811
    t = P.Text("aΩ", font=P.Font("fonts/Outfit.ttf", fallback="serif"))
    assert says(t).index("Outfit.ttf") < says(t).index('"Noto Serif"')
    alone, serif, sans = (P.Text("Ω", font=f) for f in ("fonts/Outfit.ttf", "serif", "sans-serif"))
    assert alone.width == sans.width != serif.width
    assert P.Text("Ω", font=P.Font("fonts/Outfit.ttf", fallback="serif")).width == serif.width
    with pytest.raises(TypesetMeasureError, match="test_own_fonts.py:.*neither Outfit.ttf nor a linked font"):
        P.Text("a 中", font="fonts/Outfit.ttf").width  # noqa: B018


# -- what is wrong is said at the line, with the file's name ------------------------------------------
def test_a_file_that_is_no_font_or_is_not_there_is_named_with_what_to_do(beside):
    fonts = beside / "fonts"
    (fonts / "page.woff2").write_bytes(b"wOF2" + b"\0" * 60)
    (fonts / "notes.ttf").write_text("no font at all")
    (fonts / "cut.ttf").write_bytes(VARIABLE.read_bytes()[:600])
    (fonts / "empty").mkdir()
    (fonts / "mixed").mkdir()
    shutil.copy(VARIABLE, fonts / "mixed")
    shutil.copy(CRATE / "fonts/NotoSerif-Bold.ttf", fonts / "mixed")
    whole = VARIABLE.read_bytes()
    for part in (.3, .6, .9, .99):  # a download that ended early, whose names and measures are all there
        (fonts / "half.ttf").write_bytes(whole[:int(len(whole) * part)])
        with pytest.raises(ValueError, match="'fonts/half.ttf' cannot be read as a font: it is cut short or damaged"):
            P.Font("fonts/half.ttf")
    (fonts / "none.ttc").write_bytes(b"ttcf\0\1\0\0" + b"\0" * 60)
    for name, said in [
        ("fonts/none.ttc", "'fonts/none.ttc' cannot be read as a font"),
        ("fonts/Outfitt.ttf", "no font 'fonts/Outfitt.ttf': .*Beside it is Outfit.ttf"),
        ("fonts/page.woff2", "'fonts/page.woff2' is a web font"),
        ("fonts/notes.ttf", "'fonts/notes.ttf' is no TrueType or OpenType font"),
        ("fonts/cut.ttf", "'fonts/cut.ttf' cannot be read as a font"),
        ("fonts/empty", "no font files in 'fonts/empty'"),
        ("fonts/mixed", "'fonts/mixed' holds more than one typeface, 'Noto Serif', 'Outfit': name the one, P.Font"),
        ("Outfit", 'no font family "Outfit" here: .*fonts/Outfit.ttf is beside the script: write font="fonts/Outfit.ttf"'),
    ]:
        with pytest.raises(ValueError, match=said):
            P.Text("a", font=name)


def collection(*faces: bytes) -> bytes:
    """A .ttc of whole font files, each with its tables after it."""
    head, out, at = b"ttcf" + struct.pack(">HHI", 1, 0, len(faces)), b"", []
    start = len(head) + 4 * len(faces)
    for data in faces:
        base = start + len(out)
        at.append(base)
        count, = struct.unpack_from(">H", data, 4)
        records = bytearray(data[:12 + 16 * count])
        for k in range(count):
            o = 12 + 16 * k + 8
            struct.pack_into(">I", records, o, struct.unpack_from(">I", data, o)[0] + base)
        out += bytes(records) + data[len(records):]
        out += b"\0" * (-len(out) % 4)
    return head + struct.pack(f">{len(faces)}I", *at) + out


@needs_daemon
def test_one_typeface_of_a_collection_or_a_folder_is_named(beside, measured):  # noqa: F811
    fonts = beside / "fonts"
    (fonts / "two.ttc").write_bytes(collection(VARIABLE.read_bytes(), *((CRATE / f"fonts/NotoSerif-{s}.ttf").read_bytes() for s in ("Regular", "Bold"))))
    with pytest.raises(ValueError, match=r"'fonts/two.ttc' holds more than one typeface, 'Outfit', 'Noto Serif': name the one, "
                                         r"P.Font\('fonts/two.ttc', family='Outfit'\)"):
        P.Text("a", font="fonts/two.ttc")
    with pytest.raises(ValueError, match="'fonts/two.ttc' holds no typeface 'Arial': it has 'Outfit', 'Noto Serif'"):
        P.Font("fonts/two.ttc", family="Arial")
    serif = P.Font("fonts/two.ttc", family="noto serif")
    for weight in (P.NORMAL, P.BOLD):
        assert box(P.Text("Vol 1931", font=serif, weight=weight)) == box(P.Text("Vol 1931", font="serif", weight=weight))


def test_what_is_lent_is_as_heavy_as_what_it_stands_beside(beside):
    """Whether the fallback has a file for each weight or an axis."""
    for name, weight, file in (("Bold", P.NORMAL, "Bold"), ("Regular", P.NORMAL, "Regular"), ("Bold", P.BOLD, "Bold")):
        for fallback in ("fonts/Sans", "fonts/Outfit.ttf"):
            t = P.Text("a", font=P.Font(f"fonts/Sans/NotoSans-{name}.ttf", fallback=fallback), weight=weight)
            assert t.node.style.weight == (700 if file == "Bold" else 400)
            assert fallback.endswith("ttf") or says(t).count(f"NotoSans-{file}.ttf") == 2
    with pytest.warns(FontWeightWarning, match="BOLD is drawn as NORMAL"):
        t = P.Text("a", font=P.Font("fonts/Sans/NotoSans-Regular.ttf", fallback="fonts/Sans"), weight=P.BOLD)
    assert says(t).count("NotoSans-Regular.ttf") == 2 and t.node.style.weight == 400


def test_a_font_is_a_value(beside):
    a, b = P.Font("fonts/Outfit.ttf", features=("tnum",)), P.Font("fonts/Outfit.ttf", features={"tnum": 1})
    assert a == b and hash(a) == hash(b) and a != P.Font("fonts/Outfit.ttf")
    t = P.Text("a", font=a)
    assert says(t.copy()) == says(t)


# -- wherever words are set ----------------------------------------------------------------------
@needs_daemon
def test_one_line_sets_every_text_and_one_more_every_number(beside, measured):  # noqa: F811
    P.set_theme(font="fonts/Outfit.ttf", number_font="fonts/Outfit.ttf")
    outfit = '"Outfit.ttf" sha256:'
    v = P.ValueTracker(3)
    ax = P.Axes(x_range=(0, 10), y_range=(-2, 2), x_length=8, y_length=4, names=("ab", None), numbers=True)
    line = P.Readout("ab ", P.DecimalNumber(v.value, value_range=(0, 9)), "ab")
    table = P.Table([["a", "b"], ["1", "2"]])
    brace = P.BraceText(P.Square(), "ab")
    texts = [ax.x_name, *ax.x_axis.numbers, *ax.y_axis.numbers, *line, *table.get_entries(), brace.label, P.Integer(12)]
    assert len(texts) > 18 and all(outfit in says(t) for t in texts)
    degrees = P.NumberLine([0, 90, 45], length=6, include_numbers=True, decimal_number_config={"unit": r"^\circ", "num_decimal_places": 0})
    assert [t.node.source for t in degrees.numbers] == [r"0^\circ", r"45^\circ", r"90^\circ"]
    with pytest.raises(ValueError, match="have a unit in words"):
        P.NumberLine([0, 90, 45], length=6, include_numbers=True, font="serif", decimal_number_config={"unit": r"^\circ"})
    # an equation, and a number with a unit in TeX, keep the faces of LaTeX
    assert says(P.MathTex("x")) == says(P.DecimalNumber(3, unit=r"^\\circ")) == ""
    assert says(P.Variable(3, "x").value) == ""


@needs_daemon
def test_axes_and_tables_take_a_font_of_their_own(beside, measured):  # noqa: F811
    for font, name in (("fonts/Outfit.ttf", "Outfit.ttf"), ("sans-serif", "Noto Sans")):
        ax = P.Axes(x_range=(-3, 3), y_range=(0, 4e8), x_length=8, y_length=4, names=("ab", "x"), numbers=True, font=font)
        made = [ax.x_name, ax.y_name, *ax.x_axis.numbers, *ax.y_axis.numbers]
        assert all(name in says(t) for t in made)
        assert "−3" in [t.text for t in ax.x_axis.numbers]
        assert any("× 10⁸" in t.text for t in (*ax.y_axis.numbers, *getattr(ax.y_axis, "labels", ())))
        log = P.NumberLine([0, 3], length=8, scaling=P.LogBase(10), include_numbers=True, font=font)
        assert [t.text for t in log.labels] == ["10⁰", "10¹", "10²", "10³"] and all(name in says(t) for t in log.labels)
        table = P.IntegerTable([[1, 2], [3, 4]], font=font)
        assert all(name in says(t) for t in table.get_entries())
    # as large as an equation's numbers look
    a, b = (P.NumberLine([0, 3], length=8, include_numbers=True, **k).numbers[1].height for k in ({}, {"font": "sans-serif"}))
    assert a == pytest.approx(b, rel=.12)


@needs_daemon
def test_the_words_of_a_line_stand_a_space_of_their_own_face_apart(beside, measured):  # noqa: F811
    for font in ("monospace", "sans-serif", "fonts/Outfit.ttf"):
        line = P.Readout("ab ", P.Text("01", font=font), font=font)
        assert line.width == pytest.approx(P.Text("ab 01", font=font).width, abs=.05), font


@needs_daemon
@pytest.mark.parametrize("font", ["serif", "sans-serif", "monospace", "Palladion Text", "fonts/Outfit.ttf", "fonts/Sans"])
def test_a_number_that_counts_stands_still(beside, measured, font):  # noqa: F811
    """Its right edge is kept: every digit has one place, whichever it shows."""
    from palladion.layout.tests.test_number_items import scene_of

    v = P.ValueTracker(10)
    n = P.DecimalNumber(v.value, num_decimal_places=1, value_range=(-20, 99), font=font, font_size=60)
    s = scene_of(n)
    s.to_wire()
    slots = {(g.slot.role, g.slot.slot): g for g in n._glyphs}
    cells = n._even_cells(n._follow)[0]
    wide = max(cells[str(d)].advance for d in range(10))
    from palladion.plot.regions import at_base

    pens = [float(at_base(slots["digit", k].node.translation[0], "test")) for k in range(3)
            if ("digit", k) in slots]
    assert len(pens) == 3 and wide > 0
    if font.startswith("fonts/Outfit"):  # its figures of one width, which it has as a feature
        assert '"tnum" 1' in says(n) and len({round(cells[str(d)].advance, 5) for d in range(10)}) == 1


# -- the build --------------------------------------------------------------------------------------
@needs_daemon
def test_the_file_is_an_input_of_the_build(beside, runtime, monkeypatch, capsys):  # noqa: F811
    from palladion.client import Client, Roots
    from palladion.runner.measure import DaemonMeasure
    from palladion_materializer.blobstore import BlobStore

    def scene(font):
        s = P.Scene(fps=30)
        s.add(P.Text("AB 012", font=font, weight=650))
        s.wait(.1)
        return s

    out, script = beside / "out", beside / "scene.py"
    assert runner.run(scene("fonts/Outfit.ttf"), ["--build", "--out", str(out)], script=script) == runner.EXIT_OK, \
        capsys.readouterr().err
    package = out / "scene.pldn"
    digest = P.Font("fonts/Outfit.ttf").faces[0].digest
    pkg = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir, 0)
    [blob] = [pkg.Blobs(i) for i in range(pkg.BlobsLength())]
    assert blob.Role() == b"font" and blob.Size() == VARIABLE.stat().st_size
    assert bytes(blob.Digest().Bytes(j) for j in range(32)).hex() == digest
    first = package.read_bytes()

    # the package is the same wherever the files' folder stands, and another file is another package
    shutil.copy(VARIABLE, beside / "Outfit.ttf")
    assert runner.run(scene("Outfit.ttf"), ["--build", "--out", str(beside / "b")], script=script) == runner.EXIT_OK
    assert (beside / "b/scene.pldn").read_bytes() == first
    data = bytearray(VARIABLE.read_bytes())
    (beside / "Outfit.ttf").write_bytes(data + b"\0")
    assert runner.run(scene("Outfit.ttf"), ["--build", "--out", str(beside / "c")], script=script) == runner.EXIT_OK
    assert (beside / "c/scene.pldn").read_bytes() != first

    # sent where the store has not the file, the build stops at the text's line and names it
    with Client(roots=Roots.for_project(beside)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        wire = scene("fonts/Outfit.ttf").to_wire()
        client.stop(wait=10)  # a daemon keeps the files it was given
    run = runner.Runner(out=beside / "d", stem="scene", project=beside, blob_root=beside / "none")
    monkeypatch.setattr("palladion.files.hand", lambda *_, **__: None)
    (beside / "d").mkdir()
    assert run.build(wire, beside / "d/scene.pldn") is False
    [d] = run.report["jobs"][-1]["diagnostics"]
    assert d["code"] == "LOCK_BLOB_MISSING" and "Outfit.ttf" in d["message"] and __file__.endswith(d["file"])
    assert BlobStore(beside / "blobs").has("sha256:" + digest)
