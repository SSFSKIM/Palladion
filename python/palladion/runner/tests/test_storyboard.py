"""The storyboard's pages (`--storyboard`): the frames the daemon names, twelve a page, numbered on
from page to page, and nothing left of an earlier run's. The strip (`--strip A-B`): a run of frames."""

from __future__ import annotations

from fractions import Fraction

import flatbuffers
import pytest

from palladion import runner
from palladion.runner import jobs_fb as J


def _reply(kind: str, frames=()) -> bytes:
    b = flatbuffers.Builder(64)
    J.OutcomeStart(b)
    J.OutcomeAddOk(b, True)
    ok = J.OutcomeEnd(b)
    listed = getattr(J, f"{kind}StartFramesVector", None)  # none in a FrameReply
    if listed:
        listed(b, len(frames))
        for f in reversed(frames):
            b.PrependInt64(f)
        fv = b.EndVector()
    getattr(J, f"{kind}Start")(b)
    getattr(J, f"{kind}AddOutcome")(b, ok)
    if listed:
        getattr(J, f"{kind}AddFrames")(b, fv)
    if kind == "StoryboardReply":
        J.StoryboardReplyAddPage(b, 12)
    b.Finish(getattr(J, f"{kind}End")(b))
    return bytes(b.Output())


@pytest.mark.parametrize("count, pages", [(1, [1]), (12, [12]), (30, [12, 12, 6])])
def test_a_page_for_each_twelve_frames(tmp_path, monkeypatch, count, pages):
    frames = [7 * k for k in range(count)]
    r = runner.Runner(out=tmp_path, stem="scene", project=tmp_path)
    sheets = []

    def job(name, payload, resources=(), root=""):
        if name == "storyboard":
            return _reply("StoryboardReply", frames), 0.1
        q = J.SheetRequest.GetRootAs(payload, 0)
        sheets.append((q.Out().decode(), [q.Frames(i) for i in range(q.FramesLength())], q.FirstCell(), q.Captions()))
        return _reply("SheetReply", sheets[-1][1]), 0.1

    monkeypatch.setattr(r, "_job", job)
    (tmp_path / "scene.storyboard.9.png").write_bytes(b"an earlier run's")
    (tmp_path / "scene.sheet.png").write_bytes(b"another artifact")
    assert r.storyboard(tmp_path / "scene.pldn", tmp_path, "preview", (0, 0))

    assert [len(s[1]) for s in sheets] == pages
    assert [f for s in sheets for f in s[1]] == frames
    assert [s[2] for s in sheets] == [1 + 12 * k for k in range(len(pages))] and all(s[3] for s in sheets)
    assert [s[0] for s in sheets] == [str(tmp_path / f"scene.storyboard.{k + 1}.png") for k in range(len(pages))]
    assert not (tmp_path / "scene.storyboard.9.png").exists() and (tmp_path / "scene.sheet.png").exists()


def test_only_an_earlier_runs_pages_are_cleared(tmp_path, monkeypatch):
    gone = ["a[b].storyboard.3.png", "a[b].storyboard.3.png.json", "a[b].storyboard.12.png"]
    kept = ["a[b].storyboard.png", "a[b].storyboard.x.png", "a[b].storyboard.3.png.bak", "a[b].storyboard.3x.png",
            "ab.storyboard.3.png"]  # the last is what a glob would read the stem as
    for name in gone + kept:
        (tmp_path / name).write_bytes(b"an earlier file")
    (tmp_path / "a[b].storyboard.4.png").mkdir()
    r = runner.Runner(out=tmp_path, stem="a[b]", project=tmp_path)
    monkeypatch.setattr(r, "_job", lambda *a, **k: (_reply("StoryboardReply"), 0.1))
    assert r.storyboard(tmp_path / "a[b].pldn", tmp_path, "preview", (0, 0))
    assert sorted(p.name for p in tmp_path.iterdir()) == sorted([*kept, "a[b].storyboard.4.png"])


def test_a_strip_asks_for_even_frames_of_its_run_and_the_sheet_for_the_scenes(tmp_path, monkeypatch):
    r = runner.Runner(out=tmp_path, stem="scene", project=tmp_path)
    asked = []

    def job(name, payload, resources=(), root=""):
        q = J.SheetRequest.GetRootAs(payload, 0)
        asked.append((q.FirstFrame(), q.LastFrame(), q.FramesLength(), q.Cells(), q.Captions(), q.FirstCell()))
        return _reply("SheetReply"), 0.1

    monkeypatch.setattr(r, "_job", job)
    assert r.sheet(tmp_path / "scene.pldn", tmp_path / "scene.strip.png", "preview", (0, 0), run=(832, 870))
    assert r.sheet(tmp_path / "scene.pldn", tmp_path / "scene.sheet.png", "preview", (0, 0))
    assert asked == [(832, 870, 0, 12, True, 1), (0, -1, 0, 12, False, 1)]


def test_a_sheets_frames_are_drawn_no_larger_than_its_cells_need(tmp_path, monkeypatch):
    assert runner.cell_source((0, 0)) == runner.cell_source((1920, 1080)) == runner.cell_source((3840, 2160)) == (960, 540)
    assert runner.cell_source((1080, 1920)) == (540, 960)
    assert runner.cell_source((640, 360)) == (640, 360)  # never larger than was asked for
    assert runner.cell_source((1919, 1079)) == (1919, 1079)  # no whole part has its shape
    r, asked = runner.Runner(out=tmp_path, stem="scene", project=tmp_path), []

    def job(name, payload, resources=(), root=""):
        s = J.SheetRequest.GetRootAs(payload, 0).Settings()
        asked.append((s.Width(), s.Height()))
        return _reply("SheetReply"), 0.1

    monkeypatch.setattr(r, "_job", job)
    assert r.sheet(tmp_path / "scene.pldn", tmp_path / "scene.sheet.png", "preview", (0, 0))
    assert r.sheet_of_parts([("a.pldn", "0" * 64, [40], None)], tmp_path / "film.sheet.png", "master-4k", (3840, 2160))
    assert asked == [(960, 540)] * 2


def test_a_strip_past_the_scenes_end_stops_there_and_says_so(tmp_path, monkeypatch, capsys):
    r = runner.Runner(out=tmp_path, stem="scene", project=tmp_path)
    r.report["jobs"].append({"job": "build", "frames": 293})
    asked = []

    def job(name, payload, resources=(), root=""):
        q = J.SheetRequest.GetRootAs(payload, 0)
        asked.append((q.FirstFrame(), q.LastFrame()))
        return _reply("SheetReply"), 0.1

    monkeypatch.setattr(r, "_job", job)
    for run in ((280, 294), (300, 310), (0, 292)):
        assert r.sheet(tmp_path / "scene.pldn", tmp_path / "scene.strip.png", "preview", (0, 0), run=run)
    assert asked == [(280, 292), (292, 292), (0, 292)]
    assert "past the scene's last frame, 292: this is 280-292" in capsys.readouterr().err


def test_a_sheet_of_parts_asks_for_each_packages_frames_under_its_labels(tmp_path, monkeypatch):
    r = runner.Runner(out=tmp_path, stem="film", project=tmp_path)
    asked = []

    def job(name, payload, resources=(), root=""):
        runner._check(payload, "SheetRequest")
        q = J.SheetRequest.GetRootAs(payload, 0)
        assert (name, q.Package(), q.PackageHash(), q.FramesLength()) == ("sheet", None, None, 0)
        assert (q.Out().decode(), q.Captions(), q.FirstCell()) == (str(tmp_path / "film.sheet.png"), True, 25)
        for p in (q.Parts(i) for i in range(q.PartsLength())):
            labels = None if p.LabelsIsNone() else [p.Labels(i).decode() for i in range(p.LabelsLength())]
            asked.append((p.Package().decode(), p.PackageHash().decode(), [p.Frames(i) for i in range(p.FramesLength())],
                          labels))
        return _reply("SheetReply"), 0.1

    monkeypatch.setattr(r, "_job", job)
    parts = [("a.pldn", "0" * 64, [40, 8], ["a 0:01.3", "a 0:00.2"]), ("b.pldn", "1" * 64, [3], None)]
    assert r.sheet_of_parts(parts, tmp_path / "film.sheet.png", "preview", (0, 0), first_cell=25)
    assert asked == parts


def test_a_frame_made_of_two_pictures_is_asked_for_as_one(tmp_path, monkeypatch):
    r = runner.Runner(out=tmp_path, stem="film", project=tmp_path)
    asked = []

    def job(name, payload, resources=(), root=""):
        runner._check(payload, "SheetRequest" if name == "sheet" else "FrameRequest")
        if name == "sheet":
            q = J.SheetRequest.GetRootAs(payload, 0)
            assert [q.Parts(i).Package() for i in range(q.PartsLength())] == [b"a.pldn", None, None]
            of = [(q.Parts(i), q.Parts(i).Mixed(0), q.Parts(i).Labels(0).decode()) for i in (1, 2)]
        else:
            q = J.FrameRequest.GetRootAs(payload, 0)
            assert (q.Package(), q.Out().decode()) == (None, str(tmp_path / "film.frame.png"))
            of = [(q, q.Mixed(), None)]
        for holds, m, label in of:
            refs = [(holds.Packages(i).Path().decode(), holds.Packages(i).Hash().decode()) for i in range(holds.PackagesLength())]
            over = m.Color() if m.Over() == J.Over.Color else (*refs[m.OverPackage()], m.OverFrame())
            asked.append((runner.Mixed((*refs[m.Package()], m.Frame()), over, Fraction(m.WeightNum(), m.WeightDen())), label))
        return _reply("SheetReply" if name == "sheet" else "FrameReply"), 0.1

    monkeypatch.setattr(r, "_job", job)
    a, b = ("a.pldn", "0" * 64, 285), ("b.pldn", "1" * 64, 7)
    two, one = runner.Mixed(a, b, Fraction(8, 16)), runner.Mixed(b, 0x102030, Fraction(1))
    parts = [("a.pldn", "0" * 64, [40], ["a"]), (two, "a > b"), (one, "b > #102030")]
    assert r.sheet_of_parts(parts, tmp_path / "film.sheet.png", "preview", (0, 0))
    assert r.mixed_frame(two, tmp_path / "film.frame.png", "preview", (0, 0), Fraction(19, 2))
    assert asked == [(two, "a > b"), (one, "b > #102030"), (two, None)]


@pytest.mark.parametrize("text", ["12", "9-3", "-3-9", "3-", "3-9,12", "3-99999999999"])
def test_a_strip_is_a_first_and_a_last_frame(text):
    assert runner.main_flags(["--strip", "3-3"]).strip == "3-3"
    with pytest.raises(runner.FlagError, match="--strip"):
        runner.main_flags([f"--strip={text}"], strict=False)


def test_pictures_at_an_even_step(tmp_path, monkeypatch, capsys):
    r = runner.Runner(out=tmp_path, stem="scene", project=tmp_path)
    asked = []
    monkeypatch.setattr(r, "_job", lambda name, payload, *a: (
        asked.append(J.StoryboardRequest.GetRootAs(payload, 0).Every()), (_reply("StoryboardReply"), 0.1))[1])
    for every in (0, .5):
        assert r.storyboard(tmp_path / "scene.pldn", tmp_path, "preview", (0, 0), every=every)
    assert asked == [0, .5]
    assert runner.main_flags(["--storyboard", "--every", "1"]).every == 1
    for wrong in (["--every", "1"], ["--storyboard", "--every", "0"], ["--storyboard", "--every", "nan"]):
        with pytest.raises(SystemExit):
            runner.main_flags(wrong)
    assert "--every" in capsys.readouterr().err


def test_a_films_scenes_take_the_step():
    from palladion.film.run import _shot_flags

    given = _shot_flags(runner.main_flags(["--storyboard", "--every", "2"]))
    assert given[given.index("--every") + 1] == "2.0" and "--storyboard" in given
