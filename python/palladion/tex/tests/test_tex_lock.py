"""`engine="tex"`'s lock seam (V6 M5): requests, lookup in the scene's lock, and materializing.

The tests that run TeX run where `latex` and `dvisvgm` are found and skip elsewhere, naming
what is missing; `PALLADION_REQUIRE_TEX=1` turns that skip into a failure. They assert only
what survives a TeX Live update (one SVG with glyph paths, a positive extent, equal bytes
alone and in company), never outlines.
"""

from __future__ import annotations

import hashlib
import os
import re
import stat
import xml.etree.ElementTree as ET
from pathlib import Path

import pytest

from palladion.tex import tex_lock
from palladion.tex.tex_lock import TexFailure, TexUnavailable, lookup, make_request, materialize
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.codes import LOCK_BLOB_MISMATCH, LOCK_BLOB_MISSING, LOCK_INVALID, MaterializerError
from palladion_materializer.formats import read_tex, tex_key, write_tex

PREAMBLE = "\\documentclass[preview]{standalone}\n\\usepackage{amsmath}\n\\usepackage{amssymb}\n"
TEMPLATE = "\\begin{align*}\n%s\n\\end{align*}"
SVG = b"<svg xmlns='http://www.w3.org/2000/svg'><path d='M0 0h1'/></svg>\n"


def accept(key, svg: bytes) -> None:
    ET.fromstring(svg)


@pytest.fixture
def store(tmp_path):
    return BlobStore(tmp_path / "blobs")


@pytest.fixture
def lock_dir(tmp_path):
    return tmp_path / "riemann.lock"


@pytest.fixture
def no_tools(tmp_path, monkeypatch):
    """No TeX anywhere: an empty PATH and no macOS default directory."""
    empty = tmp_path / "empty-bin"
    empty.mkdir()
    monkeypatch.setenv("PATH", str(empty))
    monkeypatch.setattr(tex_lock, "_DEFAULT_DIRS", ())
    return empty


def bind(lock_dir, store, request, data=SVG):
    return write_tex(lock_dir, "calculus", "riemann", request, store.put_bytes(data), len(data),
                     {"latex": "test"}, "test")


# --- the request ----------------------------------------------------------------------


def test_request_is_the_c6_request_with_the_fixed_arguments():
    req = make_request("x^2", PREAMBLE, TEMPLATE)
    assert req == {"source": "x^2", "preamble": PREAMBLE, "template": TEMPLATE,
                   "arguments": {"compiler": list(tex_lock.COMPILER_ARGUMENTS),
                                 "dvisvgm": list(tex_lock.DVISVGM_ARGUMENTS)}}
    assert req["arguments"]["compiler"][0] == "latex"
    assert "-no-shell-escape" in req["arguments"]["compiler"]
    assert req["arguments"]["dvisvgm"] == ["--no-fonts", "--no-styles", "--exact-bbox", "--precision=6"]
    tex_key(req)  # C6 accepts it


def test_requests_are_fresh_objects():
    a = make_request("x", PREAMBLE, TEMPLATE)
    a["arguments"]["compiler"].append("-shell-escape")
    assert make_request("x", PREAMBLE, TEMPLATE)["arguments"]["compiler"] == list(tex_lock.COMPILER_ARGUMENTS)


@pytest.mark.parametrize("source, preamble, template", [
    ("", PREAMBLE, TEMPLATE),                                    # C6: a source is non-empty
    ("x", PREAMBLE, "\\begin{align*}\\end{align*}"),             # no slot
    ("x", PREAMBLE, "%s and %s"),                                # two slots
    ("x", PREAMBLE, "\\begin{document}%s\\end{document}"),       # the document is ours
    ("x", PREAMBLE + "\\begin{document}", TEMPLATE),
    ("x\\end{document}", PREAMBLE, TEMPLATE),
    (b"x", PREAMBLE, TEMPLATE),
    ("x", None, TEMPLATE),
])
def test_malformed_requests_are_refused(source, preamble, template):
    with pytest.raises(TexFailure):
        make_request(source, preamble, template)


# --- lookup ---------------------------------------------------------------------------


def test_lookup_is_none_without_a_lock_or_an_entry(lock_dir, store):
    req = make_request("x", PREAMBLE, TEMPLATE)
    assert lookup(lock_dir, store, req) is None
    bind(lock_dir, store, make_request("y", PREAMBLE, TEMPLATE))
    assert lookup(lock_dir, store, req) is None


def test_lookup_returns_the_bound_bytes(lock_dir, store):
    req = make_request("x", PREAMBLE, TEMPLATE)
    bind(lock_dir, store, req)
    assert lookup(lock_dir, store, req) == SVG


def test_lookup_refuses_a_blob_that_does_not_hash_to_its_id(lock_dir, store):
    req = make_request("x", PREAMBLE, TEMPLATE)
    entry = bind(lock_dir, store, req)
    p = store.path(entry["blob"])
    os.chmod(p, stat.S_IWUSR | stat.S_IRUSR)
    p.write_bytes(SVG.replace(b"h1", b"h2"))  # same size, other bytes
    with pytest.raises(MaterializerError) as e:
        lookup(lock_dir, store, req)
    assert e.value.code == LOCK_BLOB_MISMATCH


def test_lookup_refuses_a_missing_blob_and_a_malformed_entry(lock_dir, store, tmp_path):
    req = make_request("x", PREAMBLE, TEMPLATE)
    bind(lock_dir, store, req)
    with pytest.raises(MaterializerError) as e:
        lookup(lock_dir, BlobStore(tmp_path / "other-blobs"), req)
    assert e.value.code == LOCK_BLOB_MISSING
    entry_file = lock_dir / "tex" / (tex_key(req).removeprefix("sha256:") + ".json")
    entry_file.write_text("{}")
    with pytest.raises(MaterializerError) as e:
        lookup(lock_dir, store, req)
    assert e.value.code == LOCK_INVALID


def test_lookup_refuses_a_malformed_request(lock_dir, store):
    with pytest.raises(TexFailure):
        lookup(lock_dir, store, {"source": "x"})


# --- materialize without running TeX --------------------------------------------------


def test_bound_requests_stand_without_tex(lock_dir, store, no_tools):
    reqs = [make_request(s, PREAMBLE, TEMPLATE) for s in ("a", "b")]
    for r in reqs:
        bind(lock_dir, store, r)
    got = materialize(lock_dir, store, "calculus", "riemann", reqs + [reqs[0]], validate=accept)
    assert got == {tex_key(r): SVG for r in reqs}


def test_a_cold_request_without_tex_is_unavailable(lock_dir, store, no_tools):
    with pytest.raises(TexUnavailable) as e:
        materialize(lock_dir, store, "calculus", "riemann", [make_request("a", PREAMBLE, TEMPLATE)],
                    validate=accept)
    assert "latex" in str(e.value)
    assert isinstance(e.value, RuntimeError)
    assert not (lock_dir / "tex").exists()


def test_an_explicit_tool_directory_that_lacks_a_tool_is_unavailable(lock_dir, store, tmp_path, no_tools):
    with pytest.raises(TexUnavailable):
        materialize(lock_dir, store, "calculus", "riemann", [make_request("a", PREAMBLE, TEMPLATE)],
                    validate=accept, texbin=tmp_path / "empty-bin")


def test_another_scenes_lock_is_refused(lock_dir, store, no_tools):
    req = make_request("a", PREAMBLE, TEMPLATE)
    bind(lock_dir, store, req)
    with pytest.raises(MaterializerError):
        materialize(lock_dir, store, "calculus", "other-scene", [req], validate=accept)


@pytest.mark.parametrize("edit", [
    lambda r: r["arguments"]["compiler"].append("-shell-escape"),
    lambda r: r["arguments"].update(compiler=["/tmp/evil/latex"]),
    lambda r: r["arguments"]["dvisvgm"].pop(),
    lambda r: r.update(template="no slot"),
    lambda r: r.update(extra=1),
])
def test_a_request_not_made_here_is_refused_before_anything_runs(lock_dir, store, edit, no_tools):
    req = make_request("a", PREAMBLE, TEMPLATE)
    edit(req)
    with pytest.raises(TexFailure):
        materialize(lock_dir, store, "calculus", "riemann", [req], validate=accept)
    assert not lock_dir.exists()


# --- with fake tools: no TeX needed, the plumbing around the tools ----------------------

FAKE_LATEX = r"""#!/bin/sh
# a stand-in latex: writes a one-page DVI whose postamble says so (or two pages for 'TWOPAGES')
case "$1" in --version) echo "FakeTeX 1.0"; exit 0;; esac
for a in "$@"; do f="$a"; done
if grep -q FAIL "$f"; then echo "! Undefined control sequence." > "${f%.tex}.log"; exit 1; fi
echo "This is FakeTeX" > "${f%.tex}.log"
grep -q LOSTCHAR "$f" && echo "Missing character: There is no X in font fake!" >> "${f%.tex}.log"
pages=1; grep -q TWOPAGES "$f" && pages=2
"$PYTHON_FOR_FAKE" - "${f%.tex}.dvi" "$pages" <<'EOF'
import struct, sys
path, pages = sys.argv[1], int(sys.argv[2])
pre = bytes([247, 2]) + struct.pack(">III", 25400000, 473628672, 1000) + bytes([0])
post_at = len(pre)
post = bytes([248]) + struct.pack(">iIIIII", -1, 25400000, 473628672, 1000, 0, 0) + struct.pack(">HH", 1, pages)
tail = bytes([249]) + struct.pack(">i", post_at) + bytes([2]) + bytes([223]) * 4
open(path, "wb").write(pre + post + tail)
EOF
"""

FAKE_DVISVGM = r"""#!/bin/sh
case "$1" in --version) echo "dvisvgm 0.0-fake"; exit 0;; esac
out=""; prev=""
for a in "$@"; do case "$prev" in -o|--output) out="$a";; esac; case "$a" in --output=*) out="${a#--output=}";; esac; prev="$a"; dvi="$a"; done
[ -n "$FAKE_DVISVGM_LOG" ] && echo "$@" >> "$FAKE_DVISVGM_LOG"
printf "<svg xmlns='http://www.w3.org/2000/svg'><path d='M0 0h%s'/></svg>\n" "$(basename "$PWD")" > "$out"
"""


@pytest.fixture
def fake_tools(tmp_path, monkeypatch, no_tools):
    import sys

    bin_dir = tmp_path / "fake-bin"
    bin_dir.mkdir()
    for name, body in (("latex", FAKE_LATEX), ("dvisvgm", FAKE_DVISVGM)):
        p = bin_dir / name
        p.write_text(body)
        p.chmod(0o755)
    monkeypatch.setenv("PYTHON_FOR_FAKE", sys.executable)
    monkeypatch.setenv("PATH", f"{bin_dir}{os.pathsep}/usr/bin{os.pathsep}/bin")
    scratch = tmp_path / "scratch-root"
    scratch.mkdir()
    monkeypatch.setattr(tex_lock.tempfile, "tempdir", str(scratch))
    return bin_dir, scratch


def test_fake_cold_requests_are_bound_and_scratch_is_removed(lock_dir, store, fake_tools):
    _, scratch = fake_tools
    reqs = [make_request(s, PREAMBLE, TEMPLATE) for s in ("a", "b", "c")]
    got = materialize(lock_dir, store, "calculus", "riemann", reqs, validate=accept)
    assert set(got) == {tex_key(r) for r in reqs}
    for r in reqs:
        entry = read_tex(lock_dir, r, store)
        assert entry["blob"] == "sha256:" + hashlib.sha256(got[tex_key(r)]).hexdigest()
        assert entry["toolchain"].keys() == {"latex", "dvisvgm"}
    assert len(set(got.values())) == 3  # each request its own document: no shared output
    assert list(scratch.iterdir()) == []


def test_fake_failure_names_the_request_and_keeps_the_others(lock_dir, store, fake_tools):
    good, bad = make_request("ok", PREAMBLE, TEMPLATE), make_request("FAIL", PREAMBLE, TEMPLATE)
    with pytest.raises(TexFailure) as e:
        materialize(lock_dir, store, "calculus", "riemann", [good, bad], validate=accept)
    assert tex_key(bad) in str(e.value) and "Undefined control sequence" in str(e.value)
    assert read_tex(lock_dir, good, store) is not None
    assert read_tex(lock_dir, bad, store) is None
    assert list(fake_tools[1].iterdir()) == []


def test_fake_more_than_one_page_is_refused(lock_dir, store, fake_tools):
    req = make_request("TWOPAGES", PREAMBLE, TEMPLATE)
    with pytest.raises(TexFailure, match="2 pages"):
        materialize(lock_dir, store, "calculus", "riemann", [req], validate=accept)
    assert read_tex(lock_dir, req, store) is None


def test_fake_missing_character_is_refused_and_binds_nothing(lock_dir, store, fake_tools):
    good, bad = make_request("ok", PREAMBLE, TEMPLATE), make_request("LOSTCHAR", PREAMBLE, TEMPLATE)
    with pytest.raises(TexFailure, match="Missing character: There is no X in font fake") as e:
        materialize(lock_dir, store, "calculus", "riemann", [good, bad], validate=accept)
    assert tex_key(bad) in str(e.value)
    assert read_tex(lock_dir, good, store) is not None and read_tex(lock_dir, bad, store) is None
    assert list(fake_tools[1].iterdir()) == []


def test_fake_relative_texbin_is_made_absolute_before_the_scratch_chdir(lock_dir, store, fake_tools, monkeypatch):
    bin_dir, _ = fake_tools
    monkeypatch.chdir(bin_dir.parent)
    tools = tex_lock.find_tools(bin_dir.name)
    assert all(p.is_absolute() and p.parent == bin_dir for p in tools.values())
    got = materialize(lock_dir, store, "calculus", "riemann", [make_request("a", PREAMBLE, TEMPLATE)],
                      validate=accept, texbin=bin_dir.name)
    assert len(got) == 1


def test_fake_validate_refusal_binds_nothing(lock_dir, store, fake_tools):
    def refuse(key, svg):
        raise ValueError("not decodable")

    req = make_request("a", PREAMBLE, TEMPLATE)
    with pytest.raises(TexFailure, match="not decodable"):
        materialize(lock_dir, store, "calculus", "riemann", [req], validate=refuse)
    assert read_tex(lock_dir, req, store) is None


def test_fake_tools_run_with_the_fixed_flags_only(lock_dir, store, fake_tools, tmp_path, monkeypatch):
    log = tmp_path / "dvisvgm.log"
    monkeypatch.setenv("FAKE_DVISVGM_LOG", str(log))
    materialize(lock_dir, store, "calculus", "riemann", [make_request("a", PREAMBLE, TEMPLATE)], validate=accept)
    args = log.read_text().split()
    assert args[:4] == ["--no-fonts", "--no-styles", "--exact-bbox", "--precision=6"]


def test_a_standing_binding_wins_a_race(lock_dir, store, fake_tools, monkeypatch):
    """Another writer bound the key between lookup and write: its blob is the truth."""
    req = make_request("a", PREAMBLE, TEMPLATE)
    real_compile = tex_lock._compile_one

    def compile_then_lose(*a, **kw):
        out = real_compile(*a, **kw)
        bind(lock_dir, store, req)
        return out

    monkeypatch.setattr(tex_lock, "_compile_one", compile_then_lose)
    assert materialize(lock_dir, store, "calculus", "riemann", [req], validate=accept) == {tex_key(req): SVG}


# --- real TeX ------------------------------------------------------------------------


def _real_tools():
    try:
        return tex_lock.find_tools()
    except TexUnavailable as e:
        if os.environ.get("PALLADION_REQUIRE_TEX") == "1":
            pytest.fail(f"PALLADION_REQUIRE_TEX=1 and {e}")
        pytest.skip(str(e))


@pytest.fixture
def real_tex(tmp_path, monkeypatch):
    _real_tools()
    scratch = tmp_path / "scratch-root"
    scratch.mkdir()
    monkeypatch.setattr(tex_lock.tempfile, "tempdir", str(scratch))
    return scratch


def _glyph_uses(svg: bytes) -> int:
    root = ET.fromstring(svg)
    assert root.tag == "{http://www.w3.org/2000/svg}svg"
    w = float(re.match(r"[0-9.]+", root.get("width")).group())
    assert w > 0
    return sum(1 for el in root.iter() if el.tag.endswith("}use"))


def test_real_tex_binds_each_equation_and_a_second_build_runs_nothing(lock_dir, store, real_tex, tmp_path,
                                                                     monkeypatch):
    sources = ["x^2", r"\int_0^1 y\,dy", r"\sum_{n=1}^\infty \frac{1}{n^2} = \frac{\pi^2}{6}"]
    reqs = [make_request(s, PREAMBLE, TEMPLATE) for s in sources]
    got = materialize(lock_dir, store, "calculus", "riemann", reqs, validate=accept)
    assert [_glyph_uses(got[tex_key(r)]) for r in reqs][0] == 2
    assert all(_glyph_uses(got[tex_key(r)]) > 2 for r in reqs[1:])
    entry = read_tex(lock_dir, reqs[0], store)
    assert entry["toolchain"]["latex"].startswith("pdfTeX") and "dvisvgm" in entry["toolchain"]["dvisvgm"]
    assert list(real_tex.iterdir()) == []

    empty = tmp_path / "nothing"
    empty.mkdir()
    monkeypatch.setenv("PATH", str(empty))
    monkeypatch.setattr(tex_lock, "_DEFAULT_DIRS", ())
    assert materialize(lock_dir, store, "calculus", "riemann", reqs, validate=accept) == got


def test_real_tex_output_does_not_depend_on_its_company(tmp_path, store, real_tex):
    """A request's bytes are its own document's: alone or beside others, numbered or not."""
    numbered = "\\begin{align}\n%s\n\\end{align}"
    target = make_request(r"\int_0^1 y\,dy", PREAMBLE, numbered)
    others = [make_request(r"\textbf{B}\,x^2 \gdef\leak{LEAK}", PREAMBLE, numbered),
              make_request(r"\mathbb{R}", PREAMBLE, numbered)]
    alone = materialize(tmp_path / "a.lock", store, "p", "a", [target], validate=accept)
    company = materialize(tmp_path / "b.lock", store, "p", "b", others + [target], validate=accept)
    assert alone[tex_key(target)] == company[tex_key(target)]


def test_real_tex_error_is_a_failure_naming_the_request(lock_dir, store, real_tex):
    good, bad = make_request("x", PREAMBLE, TEMPLATE), make_request(r"\nosuchmacro", PREAMBLE, TEMPLATE)
    with pytest.raises(TexFailure) as e:
        materialize(lock_dir, store, "calculus", "riemann", [good, bad], validate=accept)
    assert tex_key(bad) in str(e.value) and "Undefined control sequence" in str(e.value)
    assert read_tex(lock_dir, good, store) is not None and read_tex(lock_dir, bad, store) is None
    assert list(real_tex.iterdir()) == []


def test_real_tex_two_pages_are_refused(lock_dir, store, real_tex):
    req = make_request(r"x\newpage y", "\\documentclass{article}\n\\pagestyle{empty}\n", "%s")
    with pytest.raises(TexFailure, match="2 pages"):
        materialize(lock_dir, store, "calculus", "riemann", [req], validate=accept)


def test_real_tex_has_no_shell_escape(lock_dir, store, real_tex, tmp_path):
    marker = tmp_path / "escaped"
    req = make_request(r"\immediate\write18{touch " + str(marker) + "}x", PREAMBLE, TEMPLATE)
    materialize(lock_dir, store, "calculus", "riemann", [req], validate=accept)
    assert not marker.exists()


def test_real_tex_missing_character_partial_output_is_refused(lock_dir, store, real_tex):
    """latex exits 0 and writes a DVI when a font lacks a character; only the log says so."""
    lost = make_request(r"{\font\f=cmr10 \f x\char200 y}", PREAMBLE, TEMPLATE)
    good = make_request("x", PREAMBLE, TEMPLATE)
    with pytest.raises(TexFailure) as e:
        materialize(lock_dir, store, "calculus", "riemann", [good, lost], validate=accept)
    assert "Missing character: There is no" in str(e.value) and tex_key(lost) in str(e.value)
    assert read_tex(lock_dir, lost, store) is None and read_tex(lock_dir, good, store) is not None
    assert list(real_tex.iterdir()) == []


def test_real_tex_relative_texbin_keeps_the_latex_symlink_name(lock_dir, store, real_tex, tmp_path, monkeypatch):
    """A relative tool directory still works after the scratch chdir; latex stays a link named latex."""
    real = tex_lock.find_tools()
    bin_dir = tmp_path / "rel" / "bin"
    bin_dir.mkdir(parents=True)
    for name, path in real.items():
        (bin_dir / name).symlink_to(path)  # latex -> .../latex (itself a link to pdftex)
    monkeypatch.chdir(tmp_path / "rel")
    tools = tex_lock.find_tools("bin")
    assert tools["latex"] == bin_dir / "latex" and tools["latex"].is_absolute() and tools["latex"].is_symlink()
    got = materialize(lock_dir, store, "calculus", "riemann", [make_request("x^2", PREAMBLE, TEMPLATE)],
                      validate=accept, texbin="bin")
    assert _glyph_uses(next(iter(got.values()))) == 2
