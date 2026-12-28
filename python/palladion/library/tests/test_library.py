"""Ready ones by name: fetched once from a folder or an address, kept, and refused where they aren't whole. The entries are stand-ins made here."""

from __future__ import annotations

import json
import subprocess
import sys
import threading
import warnings
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import library
from palladion.figures import draft, files, vrm
from palladion.ir.diagnostics import DiagnosticError
from palladion.library import adding
from palladion.library.__main__ import main
from palladion_materializer import standin_figures
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.standins import Box, boxes_glb

FERN = dict(kind="plant", words="a fern in a pot", licence="CC-BY-4.0", source="https://example.org/fern", credit="Fern by Ada Lovelace, CC BY 4.0, example.org/fern", made="boxes")
NURSE = dict(kind="person", words="a night nurse in blue scrubs", licence="CC0-1.0", credit="nobody", source="made for a test", made="a stand-in")


def page_of(tmp_path, color=(90, 140, 80)):
    """A page as the engine's sheet has it, four pictures across."""
    at = tmp_path / "page.png"
    draft.write_png(at, np.full((720, 960, 3), color, np.uint8))
    return at


def fern(at, wide=.2, **more):
    at.write_bytes(boxes_glb([Box("pot", (-wide, -.2, 0), (wide, .2, .3)), Box("leaves", (-wide, -.3, .3), (wide, .3, .9))]))
    return at


def person(at, height=1.68):
    form = P.Scene().person("it", "somebody", height=height).form
    at.write_bytes(standin_figures.figure(form))
    return at


@pytest.fixture
def shelf(tmp_path, monkeypatch):
    """A library of this test's own, whose files lie in a folder; the folder."""
    monkeypatch.setattr(library, "ENTRIES", tmp_path / "entries")
    monkeypatch.setattr(library, "SOURCES", ())
    monkeypatch.setenv("PALLADION_HOME", str(tmp_path / "home"))
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "home/blobs"))
    monkeypatch.setenv("PALLADION_FIGURES", str(tmp_path / "figures"))
    monkeypatch.setenv("PALLADION_LIBRARY", str(tmp_path / "public"))
    files._opened.cache_clear()
    yield tmp_path / "public"
    files._opened.cache_clear()


@pytest.fixture
def both(shelf, tmp_path):
    """A plant that stands still and a person who acts."""
    adding.add("fern", str(fern(tmp_path / "fern.glb")), out=shelf, page=page_of(tmp_path), **FERN)
    adding.add("nurse", str(person(tmp_path / "it.glb")), out=shelf, page=page_of(tmp_path), **NURSE)
    return shelf


def kept(home):
    return sorted(p.name for p in (home / "blobs/sha256").glob("*/*")) if (home / "blobs/sha256").is_dir() else []


# -- what an author meets ------------------------------------------------------------------
def test_a_name_puts_it_into_the_scene_and_the_second_time_needs_no_network(both, tmp_path, monkeypatch, capfd):
    m = P.Model("fern")
    assert np.allclose([float(m.get_critical_point(w)[i]) for i, w in enumerate(np.eye(3))], (.2, .3, .9), atol=1e-6) and m["leaves"].name == "leaves"
    girl = P.Figure("nurse")
    assert "smile" in girl.words() and "right hand" in girl.words()
    assert capfd.readouterr().err.count("fetching") == 2
    monkeypatch.setenv("PALLADION_LIBRARY", str(tmp_path / "nowhere"))
    files._opened.cache_clear()
    P.Model("fern", height=2), P.Figure("nurse")
    assert "fetching" not in capfd.readouterr().err


def test_a_figures_folder_goes_in_as_it_is_and_comes_out_the_same(shelf, tmp_path):
    folder = vrm.Source(person(tmp_path / "it.glb")).write(tmp_path / "made/alina")
    e, _ = adding.add("alina-of-the-night", str(folder), out=shelf, page=page_of(tmp_path), **NURSE)
    assert set(e["files"]) == {"rig.json", "skin.npz", "look.npz", "card.toml"} and e["can"] == ["face", "speech", "hands"] and e["size"][2] == pytest.approx(1.68, abs=.02)
    ready, own = files.opened("alina-of-the-night"), files.opened(str(folder))
    assert ready.name == "alina-of-the-night" and ready.says == own.says and ready.rig.bones.keys() == own.rig.bones.keys()
    assert all(np.array_equal(ready.skins.meshes[n].points, m.points) for n, m in own.skins.meshes.items())
    assert ready.key == tuple(sorted((n, r["sha256"]) for n, r in e["files"].items()))  # the same on every computer
    with pytest.raises(DiagnosticError, match=r"P\.Figure\('alina-of-the-night'\)"):
        P.Model("alina-of-the-night")


def test_what_an_author_has_himself_goes_before_a_ready_one(both, tmp_path, monkeypatch):
    vrm.Source(person(tmp_path / "own.glb", 1.2)).write(tmp_path / "figures/nurse")
    assert P.Figure("nurse").plain.size[1][2] < 1.3
    monkeypatch.chdir(tmp_path)
    (tmp_path / "scene.py").write_text("import palladion as P\nprint(P.Model('fern').get_critical_point(P.OUT)[2])\n")
    ours = Path(__file__).parents[3]
    run = lambda: subprocess.run([sys.executable, "-c", f"from pathlib import Path; from palladion import library; library.ENTRIES = Path({str(library.ENTRIES)!r}); "  # noqa: E731
                                  "import runpy; runpy.run_path('scene.py')"], cwd=tmp_path, capture_output=True, text=True, env={**__import__("os").environ, "PYTHONPATH": f"{ours}:{ours}/palladion_materializer/src"})
    assert float(run().stdout) == pytest.approx(.9)
    (tmp_path / "fern").write_bytes(boxes_glb([Box("own", (0, 0, 0), (1, 1, 5))]))
    assert float(run().stdout) == pytest.approx(5)


def test_a_name_that_there_is_not_is_answered_with_the_nearest_and_how_a_new_one_is_made(both):
    with pytest.raises(FileNotFoundError) as x:
        P.Figure("nurze")
    assert all(s in str(x.value) for s in ("'nurse', a night nurse in blue scrubs", library.LISTS, 'scene.person("nurze"', "PALLADION_FIGURES"))
    with pytest.raises(FileNotFoundError, match="'nurse', a night nurse"):  # by a word that is said of her
        P.Figure("woman-in-scrubs")
    with pytest.raises(DiagnosticError) as x:
        P.Model("ferns")
    assert all(s in str(x.value) for s in ("'fern', a fern in a pot", library.LISTS, 'scene.thing("ferns"'))
    with pytest.raises(FileNotFoundError, match=r"doesn't act.*P\.Model\('fern'\)"):
        P.Figure("fern")


def test_the_empty_library_says_that_it_is(shelf, capsys):
    with pytest.raises(FileNotFoundError, match="None that acts comes with the engine yet.*scene.person"):
        P.Figure("nurse")
    assert main([]) == 0 and "No ready ones come with the engine yet" in capsys.readouterr().out


# -- fetching ------------------------------------------------------------------------------
class Quiet(SimpleHTTPRequestHandler):
    cut = None  # after how many bytes it hangs up

    def log_message(self, *_):
        pass

    def copyfile(self, source, out):
        if Quiet.cut is None:
            return super().copyfile(source, out)
        out.write(source.read(Quiet.cut))
        self.close_connection = True


@pytest.fixture
def server(both, monkeypatch):
    monkeypatch.setattr(ThreadingHTTPServer, "request_queue_size", 64)
    s = ThreadingHTTPServer(("127.0.0.1", 0), partial(Quiet, directory=str(both)))
    threading.Thread(target=s.serve_forever, daemon=True).start()
    monkeypatch.setattr(Quiet, "cut", None)
    monkeypatch.setenv("PALLADION_LIBRARY", f"http://127.0.0.1:{s.server_port}")
    yield s
    s.shutdown(), s.server_close()


def test_a_download_that_breaks_off_leaves_nothing_and_the_next_one_goes_through(server, tmp_path, monkeypatch):
    monkeypatch.setattr(Quiet, "cut", 100)
    with pytest.raises(DiagnosticError, match=r"model\.glb of the ready one 'fern'.*127\.0\.0\.1.*broke off after 100 of \d+ bytes"):
        P.Model("fern")
    assert kept(tmp_path / "home") == [] and not list((tmp_path / "home/blobs").glob("tmp/*"))
    monkeypatch.setattr(Quiet, "cut", None)
    P.Model("fern")
    assert kept(tmp_path / "home") == [library.entries()["fern"]["files"]["model.glb"]["sha256"]]


@pytest.mark.parametrize("lies, said", [(lambda d: bytes(len(d)), "another file"), (lambda d: d + b"more", "larger"), (None, "404")])
def test_another_file_and_none_are_refused(server, both, tmp_path, lies, said):
    at = both / library.entries()["fern"]["files"]["model.glb"]["sha256"]
    data = at.read_bytes()
    at.write_bytes(lies(data)) if lies else at.unlink()
    with pytest.raises(DiagnosticError, match=said):
        P.Model("fern")
    assert kept(tmp_path / "home") == []


def test_the_next_source_is_asked_and_what_is_cut_short_in_the_store_is_fetched_anew(server, both, tmp_path, monkeypatch):
    monkeypatch.setattr(library, "SOURCES", (str(tmp_path / "empty"), str(both)))
    monkeypatch.setenv("PALLADION_LIBRARY", "http://127.0.0.1:1")
    P.Model("fern")
    row = library.entries()["fern"]["files"]["model.glb"]
    at = BlobStore(tmp_path / "home/blobs").path("sha256:" + row["sha256"])
    at.chmod(0o644), at.write_bytes(at.read_bytes()[:50])
    P.Model("fern")
    assert at.stat().st_size == row["bytes"]


def test_without_a_place_to_fetch_from_it_says_what_is_missing(both, monkeypatch):
    monkeypatch.delenv("PALLADION_LIBRARY")
    with pytest.raises(DiagnosticError, match=r"model\.glb of the ready one 'fern' .* isn't on this computer, and no place is set.*PALLADION_LIBRARY"):
        P.Model("fern")


def test_many_who_fetch_at_once_all_have_it(server, tmp_path):
    e, out = library.entries()["nurse"], []
    all_ = [threading.Thread(target=lambda: out.append(library.files_of(e)["model.glb"].read_bytes())) for _ in range(8)]
    [t.start() for t in all_], [t.join() for t in all_]
    assert len(out) == 8 and len(set(out)) == 1 and kept(tmp_path / "home") == [e["files"]["model.glb"]["sha256"]]


def test_a_file_with_objects_in_it_is_not_opened(shelf, tmp_path):
    folder = vrm.Source(person(tmp_path / "it.glb")).write(tmp_path / "made/bad")
    adding.add("bad", str(folder), out=shelf, page=page_of(tmp_path), **NURSE)
    np.savez(tmp_path / "bad.npz", meta=np.array([print], object))
    row = adding._row(tmp_path / "bad.npz")
    (shelf / row["sha256"]).write_bytes((tmp_path / "bad.npz").read_bytes())
    at = library.ENTRIES / "bad.json"
    e = json.loads(at.read_text())
    e["files"]["skin.npz"] = row
    with pytest.raises(ValueError, match="allow_pickle"):
        files.FigureFile("bad", library.files_of({"name": "bad", **e}))


# -- the list, and credits -----------------------------------------------------------------
def test_the_list_says_what_there_is_and_draws_it(both, tmp_path, capsys):
    assert main([]) == 0
    out = capsys.readouterr().out
    assert 'P.Figure("nurse")  1.68 m high, a night nurse in blue scrubs (face, speech, hands)' in out and 'P.Model("fern")' in out
    page = Path(out.split("Their pictures: ")[1].split("\n")[0])
    seen = draft.read_png(page.read_bytes())
    assert seen.shape[1] == 2 * adding.SMALL and np.abs(seen[100, 100].astype(int) - (90, 140, 80)).max() < 6
    assert main(["scrubs"]) == 0 and "fern" not in capsys.readouterr().out.replace(library.LISTS, "")
    assert main(["plant"]) == 0 and "nurse" not in capsys.readouterr().out
    assert main(["a", "zeppelin"]) == 0 and "None of the 2 ready ones" in capsys.readouterr().out
    assert main(["fern"]) == 0
    out = capsys.readouterr().out
    assert "The end titles say: Fern by Ada Lovelace, CC BY 4.0, example.org/fern" in out
    assert Path(out.split("Its page: ")[1].split("\n")[0]).read_bytes()[:2] == b"\xff\xd8"


def test_the_list_is_there_without_its_pictures(both, tmp_path, monkeypatch, capsys):
    monkeypatch.setenv("PALLADION_LIBRARY", str(tmp_path / "nowhere"))
    assert main([]) == 0
    out = capsys.readouterr().out
    assert 'P.Model("fern")' in out and "Their pictures: can't be shown" in out


def test_a_better_one_is_shown_and_the_older_one_goes_on(both, tmp_path):
    with pytest.raises(SystemExit, match="fern-2 --better-than fern"):
        adding.add("fern", str(fern(tmp_path / "new.glb", .5)), out=both, page=page_of(tmp_path), **FERN)
    adding.add("fern-2", str(fern(tmp_path / "new.glb", .5)), out=both, page=page_of(tmp_path), better_than="fern", **FERN)
    assert [e["name"] for e in library.newest()] == ["nurse", "fern-2"]
    assert [float(P.Model(n).get_critical_point(P.RIGHT)[0]) for n in ("fern", "fern-2")] == pytest.approx([.2, .5])


def test_the_end_titles_name_whom_a_licence_asks_for(both, tmp_path):
    line = FERN["credit"]
    film = tmp_path / "film.py"
    film.write_text('CAST = {"plant": "fern"}\nP.Figure("nurse")\n')
    assert library.credits(film) == library.credits("nurse", "fern") == P.library.credits(str(film), "fern") == line
    film.write_text('scene.thing("fern", "a fern")\nP.Text("fern")\n')
    assert library.credits(film) == ""
    with pytest.raises(library.NotThere, match="neither a script"):
        library.credits("frn")


# -- adding --------------------------------------------------------------------------------
def test_an_entry_is_measured_and_what_to_upload_lies_by_digest(both, tmp_path):
    e = library.entries()["fern"]
    assert e["size"] == [.4, .6, .9] and e["triangles"] == 24 and not e["acts"] and e["can"] == []
    assert library.entries()["nurse"]["can"] == ["face", "speech", "hands"]
    named = {r["sha256"] for x in library.entries().values() for r in (*x["files"].values(), x["page"], x["small"])}
    assert {p.name for p in both.iterdir()} == named and all(adding._row(p)["sha256"] == p.name for p in both.iterdir())


@pytest.mark.parametrize("more, why", [(dict(licence=""), "licence"), (dict(source=" "), "source"), (dict(credit=""), "credit"), (dict(credit="nobody"), "asks that somebody"), (dict(made=None), "--made"),
                                       (dict(better_than="moss"), "no such entry"), (dict(kind="person"), "acts")])
def test_an_entry_that_lacks_something_is_refused(shelf, tmp_path, more, why):
    with pytest.raises(SystemExit, match=why):
        adding.add("fern", str(fern(tmp_path / "fern.glb")), out=shelf, page=page_of(tmp_path), **{**FERN, **more})
    assert not library.entries() and not shelf.exists()


def test_a_large_one_needs_a_word(shelf, tmp_path, monkeypatch):
    monkeypatch.setattr(adding, "MOST", 1000)
    with pytest.raises(SystemExit, match="--large"):
        adding.add("fern", str(fern(tmp_path / "fern.glb")), out=shelf, page=page_of(tmp_path), **FERN)
    adding.add("fern", str(fern(tmp_path / "fern.glb")), out=shelf, page=page_of(tmp_path), large=True, **FERN)


@pytest.mark.parametrize("name", ["Fern", "../fern", "fern.glb", "a--b", "credits", "plant", ""])
def test_a_name_is_plain(shelf, tmp_path, name):
    with pytest.raises(SystemExit, match="a name is small letters"):
        adding.add(name, str(fern(tmp_path / "fern.glb")), out=shelf, page=page_of(tmp_path), **FERN)


def test_a_made_asset_goes_in_by_its_lock(shelf, tmp_path, monkeypatch):
    from palladion.assets.tests.test_figures import asked, settled

    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "film"}))
    scene = P.Scene()
    scene.lock_dir = tmp_path / "ward.lock"
    asked(scene, "bird with wings", "heron")
    settled(tmp_path, scene, "bird with wings")
    e, _ = adding.add("heron", f"{tmp_path / 'ward.lock'}:heron", kind="creature", words="a grey heron", licence="CC0-1.0", credit="nobody", source="ours", out=shelf, page=page_of(tmp_path))
    assert e["made"].startswith("the whole: our recipe figure") and set(e["files"]) == {"model.glb", "card.toml"} and e["can"] == ["wings"]
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        assert "wings open" in P.Figure("heron").words()
    with pytest.raises(SystemExit, match="has no 'crow', but heron"):
        adding.add("crow", f"{tmp_path / 'ward.lock'}:crow", kind="creature", words="a crow", licence="CC0-1.0", credit="nobody", source="ours", out=shelf)


def test_what_is_not_public_yet_is_told_before_the_entry_is_committed(both, server, monkeypatch, capsys):
    monkeypatch.setattr(library, "SOURCES", (f"http://127.0.0.1:{server.server_port}",))
    assert main(["check"]) == 0 and "all files of 2 entries are there" in capsys.readouterr().out
    (both / library.entries()["fern"]["files"]["model.glb"]["sha256"]).unlink()
    assert main(["check", "nurse"]) == 0
    assert main(["check"]) == 1 and "fern: model.glb" in capsys.readouterr().out


def test_every_entry_that_ships_is_whole():
    there = library.entries()
    assert not there or library.SOURCES, "entries ship, and SOURCES names no place that has their files"
    for n, e in there.items():
        assert library.NAME.fullmatch(n) and n not in adding.RESERVED and e["kind"] in library.KINDS and all(e[k] for k in ("words", "licence", "source", "made")), n
        assert e.get("better_than", n) in there and ("BY" not in e["licence"].upper().split("-") or e["credit"]), n
        assert all(len(r["sha256"]) == 64 and r["bytes"] > 0 for r in (*e["files"].values(), e["page"], e["small"])), n
