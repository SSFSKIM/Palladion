"""Ready ones by name: fetched once from a folder or an address, kept, and refused where they aren't whole. The entries are stand-ins made here."""

from __future__ import annotations

import json
import os
import re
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
    monkeypatch.setattr(library, "taken", set())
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


def test_a_kept_file_that_was_damaged_is_fetched_anew_or_refused_by_name(both, tmp_path, monkeypatch):
    P.Model("fern")
    at = BlobStore(tmp_path / "home/blobs").path("sha256:" + library.entries()["fern"]["files"]["model.glb"]["sha256"])
    good = at.read_bytes()

    def damage():
        at.chmod(0o644), at.write_bytes(good[:-1] + bytes([good[-1] ^ 1]))  # as large as before

    damage()
    P.Model("fern")
    assert at.read_bytes() == good
    damage()
    monkeypatch.setenv("PALLADION_LIBRARY", str(tmp_path / "nowhere"))
    with pytest.raises(DiagnosticError, match=r"model\.glb of the ready one 'fern' .* is damaged on this computer, and could not be fetched"):
        P.Model("fern")


def test_a_ready_figure_is_read_from_its_own_files_alone(shelf, tmp_path, monkeypatch):
    folder = vrm.Source(person(tmp_path / "it.glb")).write(tmp_path / "made/plain")
    (folder / "plain.look.npz").unlink()
    adding.add("plain", str(folder), out=shelf, page=page_of(tmp_path), **NURSE)
    stray = tmp_path / "run/plain"
    stray.mkdir(parents=True)
    np.savez(stray / "plain.look.npz", meta=json.dumps({}), stray=np.zeros(3))
    monkeypatch.chdir(tmp_path / "run")
    assert files.opened("plain").pictures == {}
    with pytest.raises(KeyError, match="card.toml"):
        files.FigureFile("plain", {n: p for n, p in library.files_of(library.entries()["plain"]).items() if n != "card.toml"})


def test_without_a_place_to_fetch_from_it_says_what_is_missing(both, monkeypatch):
    monkeypatch.delenv("PALLADION_LIBRARY")
    with pytest.raises(DiagnosticError, match=r"model\.glb of the ready one 'fern' .* isn't on this computer, and no place is set.*PALLADION_LIBRARY"):
        P.Model("fern")


class Api(SimpleHTTPRequestHandler):
    """A private repository's release: its plain address says 404, and the API gives a file to who is logged in, by a redirect to
    another host, which refuses one who brings the login along."""

    folder, heads, breaks = None, [], 0

    def log_message(self, *a):
        pass

    def answer(self, code, body=b"", **heads):
        self.send_response(code)
        for k, v in {**heads, "Content-Length": str(len(body))}.items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        said, path = self.headers.get("Authorization"), self.path
        Api.heads.append((path, said))
        names = sorted(p.name for p in Api.folder.iterdir())
        if path.startswith("/store/"):
            return self.answer(400) if said else self.answer(200, (Api.folder / path.removeprefix("/store/")).read_bytes())
        if said != "Bearer good":
            return self.answer(404)
        if Api.breaks:  # the line drops in the middle of an answer
            Api.breaks -= 1
            self.send_response(200), self.send_header("Content-Length", "90"), self.end_headers()
            self.wfile.write(b'{"id"')
            return
        if path == "/repos/o/r/releases/tags/library-1":
            return self.answer(200, b'{"id": 7}')
        if path.startswith("/repos/o/r/releases/7/assets?"):  # two to a page
            first = 2 * int(path.split("page=")[-1]) - 2
            return self.answer(200, json.dumps([{"id": i, "name": n, "state": "uploaded"} for i, n in enumerate(names)][first:first + 2]).encode())
        number = path.removeprefix("/repos/o/r/releases/assets/")
        assert self.headers["Accept"] == "application/octet-stream"
        self.answer(302, Location=f"http://localhost:{self.server.server_port}/store/{names[int(number)]}")


@pytest.fixture
def private(both, tmp_path, monkeypatch):
    """The library in such a release, this computer without a login; what sets one."""
    s = ThreadingHTTPServer(("127.0.0.1", 0), Api)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    here = f"http://127.0.0.1:{s.server_port}"
    monkeypatch.setattr(Api, "folder", both), monkeypatch.setattr(Api, "heads", []), monkeypatch.setattr(Api, "breaks", 0)
    monkeypatch.setattr(library, "API", here), monkeypatch.setattr(library, "SOURCES", (f"{here}/o/r/releases/download/library-1",))
    monkeypatch.setattr(library, "RELEASE", re.compile(rf"{here}/(o/r)/releases/download/(library-1)"))
    for name in ("PALLADION_LIBRARY", "GH_TOKEN", "GITHUB_TOKEN"):
        monkeypatch.delenv(name, raising=False)
    (tmp_path / "bin").mkdir()

    def login(said=None, **variables):
        gh = tmp_path / "bin/gh"
        gh.write_text(f"#!/bin/sh\n[ \"$1 $2\" = 'auth token' ] && {f'echo {said}' if said else 'exit 1'}\n")
        gh.chmod(0o755)
        for k, v in variables.items():
            monkeypatch.setenv(k, v)
        library._login.cache_clear(), library._assets.cache_clear()

    monkeypatch.setenv("PATH", f"{tmp_path / 'bin'}:{os.environ['PATH']}")
    login()
    yield login
    library._login.cache_clear(), library._assets.cache_clear()
    s.shutdown(), s.server_close()


@pytest.mark.parametrize("by", [{"said": "good"}, {"GH_TOKEN": "good"}, {"GITHUB_TOKEN": "good"}, {"said": "bad", "GH_TOKEN": "good", "GITHUB_TOKEN": "bad"}])
def test_a_private_release_gives_its_files_to_who_is_logged_in(private, tmp_path, by):
    private(**by)
    P.Figure("nurse"), P.Model("fern")
    there = library.entries()
    assert set(kept(tmp_path / "home")) == {r["sha256"] for e in there.values() for r in e["files"].values()}
    assert sum("/releases/tags/" in path for path, _ in Api.heads) == 1  # the list of them is asked for once
    assert all(said is None for path, said in Api.heads if not path.startswith("/repos/"))  # and the login goes to the API alone


@pytest.mark.parametrize("token, said", [(None, "has no login to GitHub"), ("bad", "says 404 to this computer's login")])
def test_without_a_login_that_may_read_it_it_says_what_to_do(private, tmp_path, token, said):
    private(token)
    with pytest.raises(DiagnosticError, match=rf"model\.glb of the ready one 'fern'.*{said}.*gh auth login.*GH_TOKEN.*PALLADION_LIBRARY"):
        P.Model("fern")
    assert kept(tmp_path / "home") == []


def test_a_login_that_is_none_is_never_shown(private):
    private(GH_TOKEN="sec\nret")
    with pytest.raises(DiagnosticError, match="isn't one word") as x:
        P.Model("fern")
    assert "sec" not in str(x.value) and "ret\n" not in str(x.value)


def test_a_line_that_drops_while_the_release_is_listed_is_asked_again_and_then_told(private, monkeypatch):
    private("good")
    monkeypatch.setattr(Api, "breaks", 1)
    P.Model("fern")
    private("good")
    monkeypatch.setattr(Api, "breaks", 9)
    with pytest.raises(library.NotThere, match="nurse.* could not be fetched.*IncompleteRead"):
        P.Figure("nurse")


def test_a_private_release_that_lacks_a_file_says_so(private, both):
    private("good")
    (both / library.entries()["fern"]["files"]["model.glb"]["sha256"]).unlink()
    with pytest.raises(DiagnosticError, match="the release has no such file"):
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


def test_what_its_maker_keeps_users_from_is_said_with_the_licence(shelf, tmp_path, capsys):
    adding.add("fern", str(fern(tmp_path / "fern.glb")), out=shelf, page=page_of(tmp_path), **FERN, limits="Not for training rival models.")
    assert main(["fern"]) == 0 and "Its limits: Not for training rival models." in capsys.readouterr().out
    adding.add("moss", str(fern(tmp_path / "fern.glb")), out=shelf, page=page_of(tmp_path), **FERN)
    assert main(["moss"]) == 0 and "limits" not in capsys.readouterr().out and "limits" not in library.entries()["moss"]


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


def test_the_end_titles_name_whom_the_run_has_taken_from(both, tmp_path, monkeypatch):
    assert P.library.credits() == ""
    P.Figure("nurse")
    assert library.credits() == ""  # her licence asks for nobody
    for name in ("fe" + "rn",):  # which no reading of the text finds
        P.Model(name)
    assert library.credits() == library.credits("nurse", "fern") == FERN["credit"]
    with pytest.raises(library.NotThere, match="no ready one"):
        library.credits("frn")


def test_one_that_was_taken_before_in_this_process_counts_too(shelf, tmp_path):
    adding.add("lady", str(person(tmp_path / "it.glb")), out=shelf, page=page_of(tmp_path), **{**NURSE, "credit": "Lady by Ada"})
    P.Figure("lady")
    library.taken.clear()
    P.Figure("lady")
    assert library.credits() == "Lady by Ada"


def test_a_fern_of_ones_own_owes_nobody_anything(both, tmp_path, monkeypatch):
    vrm.Source(person(tmp_path / "own.glb")).write(tmp_path / "figures/nurse")
    monkeypatch.setattr(library, "entries", lambda there=library.entries(): {n: {**e, "credit": "somebody"} for n, e in there.items()})
    P.Figure("nurse"), P.Scene().thing("fern", "a fern", height=.3)
    assert library.credits() == ""


def test_the_command_reads_a_scripts_text_and_says_that_it_is_no_more(both, tmp_path, capsys):
    film = tmp_path / "film.py"
    film.write_text('CAST = {"plant": "fern"}\nP.Figure("nurse")\n')
    assert main(["credits", str(film)]) == 0
    said = capsys.readouterr()
    assert said.out.strip() == FERN["credit"] and "One that code puts together is missed" in said.err
    film.write_text('scene.thing("fern", "a fern")\nP.Text("fern")\n')
    assert main(["credits", str(film)]) == 0 and "nobody" in capsys.readouterr().out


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


def test_a_figures_folder_with_a_file_that_nobody_knows_is_refused(shelf, tmp_path):
    folder = vrm.Source(person(tmp_path / "it.glb")).write(tmp_path / "made/clad")
    (folder / "clad.under.wool").write_bytes(b"")
    with pytest.raises(SystemExit, match=r"holds clad\.under\.wool.*PARTS"):
        adding.add("clad", str(folder), out=shelf, page=page_of(tmp_path), **NURSE)
    assert not library.entries()


@pytest.mark.parametrize("which", ["the list", "model/gltf-binary", "application/toml", "sheet"])
def test_a_made_asset_that_is_damaged_in_the_store_is_refused(shelf, tmp_path, monkeypatch, which):
    from palladion_materializer.formats.files import read_files

    lock, store = heron(tmp_path, monkeypatch)
    entry = json.loads((at := next((tmp_path / "ward.lock").rglob("heron.json"))).read_text())
    if which == "sheet":
        blob = entry["sheet"] = store.put_bytes(page_of(tmp_path).read_bytes())
        at.write_text(json.dumps(entry))
    else:
        blob = entry["blob"] if which == "the list" else next(r["blob"] for r in read_files(entry["blob"], store)["files"] if r["media_type"] == which)
    p = store.path(blob)
    was = p.read_bytes()
    p.chmod(0o644), p.write_bytes(was[:-1] + bytes([was[-1] ^ 1]))
    with pytest.raises(SystemExit, match=f"heron.*{blob}"):
        adding.add("heron", f"{lock}:heron", kind="creature", words="a grey heron", licence="CC0-1.0", credit="nobody", source="ours", out=shelf)
    assert not library.entries() and not shelf.exists()


def heron(tmp_path, monkeypatch):
    """A made asset in a lock, and the store that has it."""
    from palladion.assets.tests.test_figures import asked, settled

    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "film"}))
    scene = P.Scene()
    scene.lock_dir = tmp_path / "ward.lock"
    asked(scene, "bird with wings", "heron")
    settled(tmp_path, scene, "bird with wings")
    return tmp_path / "ward.lock", BlobStore(tmp_path / "blobs")


def test_a_made_asset_goes_in_by_its_lock(shelf, tmp_path, monkeypatch):
    heron(tmp_path, monkeypatch)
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


def test_the_same_sign_in_a_model_a_figures_folder_and_their_entries(shelf, tmp_path):
    from palladion_materializer.standins import pack

    at = person(tmp_path / "from.glb")
    g = vrm.Glb(at)
    g.json["asset"]["generator"] = "https://tripo3d.ai"
    at.write_bytes(pack(g.json, g.body))
    folder = vrm.Source(at).write(tmp_path / "made/alina")
    expected = [{"generator": "https://tripo3d.ai"}]
    assert json.loads((folder / "alina.rig.json").read_text())["signs"] == expected
    for name, where in (("one", folder), ("two", at)):
        entry, _ = adding.add(name, str(where), out=shelf, page=page_of(tmp_path), **NURSE)
        assert entry["signs"] == expected and entry["made"] == NURSE["made"]


def test_a_library_model_with_inline_and_separate_texture_signs(shelf, tmp_path):
    import base64
    import struct
    import zlib

    from palladion_materializer.standins import pack

    folder = tmp_path / "leaves"
    folder.mkdir()
    at = fern(folder / "plant.glb")
    g = vrm.Glb(at)

    def picture(label):
        data = page_of(tmp_path).read_bytes()
        chunk = b"tEXtAIGC\0" + label
        return data[:33] + struct.pack(">I", len(chunk) - 4) + chunk + struct.pack(">I", zlib.crc32(chunk)) + data[33:]

    (folder / "a leaf.png").write_bytes(picture(b"one"))
    g.json["images"] = [{"uri": "a%20leaf.png"}, {"uri": "data:image/png;base64," + base64.b64encode(picture(b"two")).decode()}]
    at.write_bytes(pack(g.json, g.body))
    entry, _ = adding.add("fern", str(folder), out=shelf, page=page_of(tmp_path), **FERN)
    assert entry["signs"] == [{"AIGC": "one"}, {"AIGC": "two"}]
