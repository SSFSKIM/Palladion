"""A generated video's conditioning frames (C3 V3; C1's frame descriptor, anchor form; C6-D10):
`first=` and `last=` and `scene.frame(anchor, edge, offset)` write `render` sources whose
descriptor is `{"v": 1, "anchor", "edge", "offset"}` over the half-open span [start, end), so
`first=True` is (start, -1) and `last=True` is (end, 0). What the SDK can prove without the
solve it refuses at the author's line: a frame inside the requesting clip's own span, an
anchor that is no placed video, a frame off the scene's grid, and a ring of clips that
condition on each other (`CONDITIONING_CYCLE`); every other ring is C6's at materialize."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from palladion import runner
from palladion.generation.tests.test_generation import BLOB, IMAGE_MODEL, here
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import load_manifest, request_hash

NAME = "test_video_conditioning.py"


def scene(tmp_path: Path) -> Scene:
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    return s


def render(anchor: str, edge: str, offset: int) -> dict:
    return {"kind": "render", "frame": {"v": 1, "anchor": anchor, "edge": edge, "offset": offset}}


def at(e, line: int) -> bool:
    return (Path(e.file).name, e.line) == (NAME, line)


# -- what the verb writes ------------------------------------------------------------------------
def test_first_and_last_true_are_the_frames_just_outside_the_clip(tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/b", "push in", duration_s=2, first=True, last=True)
    assert vid.request["conditioning"] == [
        {"role": "first_frame", "source": render("gen/b", "start", -1)},
        {"role": "last_frame", "source": render("gen/b", "end", 0)}]
    assert "conditioning" not in s.video("gen/c", "push in", duration_s=2).request  # text-only by default


def test_scene_frame_names_any_frame_of_a_video_and_moving_it_changes_no_request(tmp_path) -> None:
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2)
    b = s.video("gen/b", "pull out", duration_s=2, first=s.frame(a, "end", -1))
    c = s.video("gen/c", "pull out", duration_s=2, first=s.frame("gen/a", "start"))
    assert b.request["conditioning"] == [{"role": "first_frame", "source": render("gen/a", "end", -1)}]
    assert c.request["conditioning"] == [{"role": "first_frame", "source": render("gen/a", "start", 0)}]
    # the descriptor is outside the request's identity (C6-D6): re-anchoring spends nothing
    same = scene(tmp_path / "other")
    same.video("gen/a", "push in", duration_s=2)
    moved = same.video("gen/b", "pull out", duration_s=2, first=True)
    assert request_hash(moved.request) == request_hash(b.request)


def test_first_and_last_take_an_image_or_a_blob(tmp_path) -> None:
    s = scene(tmp_path)
    still = s.image("gen/still", "a still", model=IMAGE_MODEL)
    vid = s.video("gen/clip", "push in", duration_s=2, first=still, last=BLOB)
    assert vid.request["conditioning"] == [
        {"role": "first_frame", "source": {"kind": "asset", "id": "gen/still"}},
        {"role": "last_frame", "source": {"kind": "blob", "blob": BLOB}}]


def test_a_last_frame_alone_is_c6s_refusal_at_the_authors_line(tmp_path) -> None:
    s = scene(tmp_path)
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/clip", "push in", duration_s=2, last=True)
    assert e.value.code == "CONDITIONING_UNSUPPORTED" and at(e.value, line)
    assert s.video("gen/clip", "push in", duration_s=2, first=True, last=True)  # the remedy: a first frame too


def test_an_image_may_take_a_rendered_frame_as_a_reference(tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2)
    img = s.image("gen/still", "the clip's end, restyled", model=IMAGE_MODEL, references=(s.frame(vid, "end", -1),))
    assert img.request["conditioning"] == [{"role": "reference", "source": render("gen/clip", "end", -1)}]


# -- scene.frame's own refusals ----------------------------------------------------------------------
def test_scene_frame_refuses_what_is_not_a_frame_of_a_video(tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2)
    still = s.image("gen/still", "a still", model=IMAGE_MODEL)
    with pytest.raises(ValueError, match="edge is 'start' or 'end'"):
        s.frame(vid, "middle")
    with pytest.raises(TypeError, match="offset is a whole number of frames"):
        s.frame(vid, "end", 0.5)
    with pytest.raises(ValueError, match="'gen/still' is an image request.*anchor on a generated video"):
        s.frame(still)
    with pytest.raises(ValueError, match="'gen/still' is an image request"):
        s.frame("gen/still")
    other = scene(tmp_path / "other")
    with pytest.raises(ValueError, match="another scene"):
        s.frame(other.video("gen/x", "push in", duration_s=2))
    with pytest.raises(ValueError, match="another scene"):
        s.video("gen/y", "push in", duration_s=2, first=other.frame("gen/x"))
    assert s.frame(vid, "end", -1).descriptor == {"v": 1, "anchor": "gen/clip", "edge": "end", "offset": -1}


@pytest.mark.parametrize("edge, offset", [("start", 0), ("start", 59), ("end", -1), ("end", -60)])
def test_a_frame_inside_the_requesting_clips_own_span_is_refused_at_the_call(tmp_path, edge, offset) -> None:
    s = scene(tmp_path)  # 2 s at 30 fps: the span is frames [0, 60) from its start
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/clip", "push in", duration_s=2, first=s.frame("gen/clip", edge, offset))
    assert e.value.code == "CONDITIONING_CYCLE" and at(e.value, line)
    assert "its own span" in str(e.value) and "first=True" in str(e.value) and s.requests == []
    vid = s.video("gen/clip", "push in", duration_s=2, first=True)  # the remedy
    s.timeline = Sequential(Wait(1, key="before"), vid)
    s.to_wire()


@pytest.mark.parametrize("edge, offset", [("start", 60), ("end", -61)])
def test_a_frame_just_outside_the_own_span_is_not_refused(tmp_path, edge, offset) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2, first=s.frame("gen/clip", edge, offset))
    s.timeline = Sequential(Wait(3, key="before"), vid, Wait(3, key="after"))
    s.to_wire()


# -- the compile's refusals -----------------------------------------------------------------------------
def test_back_to_back_clips_conditioned_on_each_other_are_a_ring(tmp_path) -> None:
    s = scene(tmp_path)
    line_a = here()
    a = s.video("gen/a", "push in", duration_s=2, first=True, last=True)
    line_b = here()
    b = s.video("gen/b", "pull out", duration_s=2, first=True)
    s.timeline = Sequential(Wait(1, key="before"), a, b, Wait(1, key="after"))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert e.value.code == "CONDITIONING_CYCLE" and at(e.value, line_b)
    assert f"{NAME}:{line_a}" in str(e.value) and "Condition forward only" in str(e.value)
    remedy(tmp_path / "fixed").to_wire()


def remedy(tmp_path: Path) -> Scene:
    """The ring's remedy: A takes no frame from B, so B waits for A (C6-D10) and A is made first."""
    s2 = scene(tmp_path)
    a = s2.video("gen/a", "push in", duration_s=2, first=True)
    b = s2.video("gen/b", "pull out", duration_s=2, first=True)
    s2.timeline = Sequential(Wait(1, key="before"), a, b, Wait(1, key="after"))
    return s2


def test_pld_ir_builds_the_rings_remedy(pld_ir, tmp_path) -> None:
    p = pld_ir.build(remedy(tmp_path))
    assert p.returncode == 0, p.stderr


def test_frames_anchored_inside_each_others_spans_are_a_ring_wherever_placed(tmp_path) -> None:
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2, first=s.frame("gen/b", "start", 10))
    line = here()
    b = s.video("gen/b", "pull out", duration_s=2, first=s.frame("gen/a", "end", -1))
    s.timeline = Parallel(Sequential(Wait(1), a), Sequential(Wait(5), b))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert e.value.code == "CONDITIONING_CYCLE" and at(e.value, line)


def test_a_ring_through_an_asset_source_is_refused(tmp_path) -> None:
    s = scene(tmp_path)
    b = s.video("gen/b", "pull out", duration_s=2, first=s.frame("gen/a", "end", -1))
    a = s.video("gen/a", "push in", duration_s=2, reference_video=b)
    s.timeline = Sequential(Wait(1), a, b)
    with pytest.raises(DiagnosticError, match="gen/a.*gen/b|gen/b.*gen/a") as e:
        s.to_wire()
    assert e.value.code == "CONDITIONING_CYCLE"


def test_clips_with_time_between_them_are_no_proved_ring(tmp_path) -> None:
    """A's last frame is the Wait's, and so is B's first: nothing the SDK can prove, and no
    ring C6 would find either."""
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2, first=True, last=True)
    b = s.video("gen/b", "pull out", duration_s=2, first=True)
    s.timeline = Sequential(Wait(1), a, Wait(1), b, Wait(1))
    s.to_wire()


def test_an_anchor_that_is_no_placed_video_is_refused_at_its_line(tmp_path) -> None:
    s = scene(tmp_path)
    line = here()
    a = s.video("gen/a", "push in", duration_s=2, first=s.frame("gen/elsewhere", "end", 0))
    s.timeline = Sequential(Wait(1), a)
    with pytest.raises(ValueError, match=rf"{NAME}:{line}: .*'gen/elsewhere', which is no video of this scene"):
        s.to_wire()
    s2 = scene(tmp_path / "unplaced")
    later = s2.video("gen/later", "push in", duration_s=2)
    a2 = s2.video("gen/a", "push in", duration_s=2, first=s2.frame(later, "end", -1))
    s2.timeline = Sequential(Wait(1), a2)
    with pytest.raises(ValueError, match="'gen/later', which is not on this scene's timeline: drop first=; "
                                         "or, if gen/later is placed"):
        s2.to_wire()
    s2.timeline = Sequential(Wait(1), a2, later)  # the remedy
    s2.to_wire()


def test_a_copy_placed_instead_of_its_video_is_the_anchor(tmp_path) -> None:
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2, first=True, last=True)
    b = s.video("gen/b", "pull out", duration_s=2, first=True)
    s.timeline = Sequential(Wait(1), a.copy(), b, Wait(1))  # the ring is the copy's as the original's
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert e.value.code == "CONDITIONING_CYCLE"
    s.timeline = Sequential(Wait(1), a.copy(), Wait(1), b, Wait(1))
    s.to_wire()


def test_a_frame_before_the_scene_or_after_it_is_refused(tmp_path) -> None:
    s = scene(tmp_path)
    line = here()
    a = s.video("gen/a", "push in", duration_s=2, first=True)
    s.timeline = a
    with pytest.raises(ValueError, match=rf"{NAME}:{line}: .*before the scene's first frame"):
        s.to_wire()
    s.timeline = Sequential(Wait(1), a)  # the remedy
    s.to_wire()
    s2 = scene(tmp_path / "end")
    b = s2.video("gen/b", "push in", duration_s=2, first=True, last=True)
    s2.timeline = Sequential(Wait(1), Sequential(b))
    with pytest.raises(ValueError, match="after the scene's last frame"):
        s2.to_wire()
    s2.timeline = Sequential(Wait(1), b, Wait(1))  # the remedy
    s2.to_wire()


def test_the_runner_writes_the_descriptors_c6_reads(tmp_path) -> None:
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2)
    s.video("gen/b", "pull out", duration_s=2, first=True, last=s.frame(a, "start", 0))
    doc = runner.write_requests(s, tmp_path / "scene.py", tmp_path / "requests.json")
    loaded = load_manifest(tmp_path / "requests.json")
    assert [r["conditioning"] for r in loaded["requests"] if r["id"] == "gen/b"] == [[
        {"role": "first_frame", "source": render("gen/b", "start", -1)},
        {"role": "last_frame", "source": render("gen/a", "start", 0)}]]
    assert doc is not None


CONDITIONING_REFUSALS = [
    ("first= of no kind", lambda s, o: s.video("gen/v", "p", duration_s=2, first=42)),
    ("last= without first=", lambda s, o: s.video("gen/v", "p", duration_s=2, last=True)),
    ("a frame inside its own span", lambda s, o: s.video("gen/v", "p", duration_s=2,
                                                         first=s.frame("gen/v", "end", -1))),
    ("a frame of another scene", lambda s, o: s.video("gen/v", "p", duration_s=2, first=o.frame("gen/x"))),
    ("an image of another scene as first=", lambda s, o: s.video("gen/v", "p", duration_s=2, first=o.image(
        "gen/o", "p", model=IMAGE_MODEL))),
    ("a duplicate id with a bad first=", lambda s, o: s.video("gen/taken", "p", duration_s=2, first=42)),
    ("a rendered frame as reference video", lambda s, o: s.video("gen/v", "p", duration_s=2,
                                                                 reference_video=s.frame("gen/taken"))),
]


@pytest.mark.parametrize("name, how", CONDITIONING_REFUSALS, ids=[r[0] for r in CONDITIONING_REFUSALS])
def test_a_refused_conditioned_declaration_leaves_its_scene_as_it_was(tmp_path, name, how) -> None:
    from palladion.generation.tests.test_video_record import _state

    s = scene(tmp_path)
    s.video("gen/taken", "a clip", duration_s=2)
    other = scene(tmp_path / "other")
    before = _state(s)
    with pytest.raises(Exception):
        how(s, other)
    assert _state(s) == before, name


# -- the read of head B (fixes) ------------------------------------------------------------------
def test_a_frame_that_shows_two_clips_waits_on_both(tmp_path) -> None:
    """A's last frame is the first of B and of C, which start together after A: the ring A-C is
    refused whichever sibling is listed first."""
    for order in ("bc", "cb"):
        s = scene(tmp_path / order)
        a = s.video("gen/a", "push in", duration_s=2, first=True, last=True)
        b = s.video("gen/b", "text only", duration_s=2)
        c = s.video("gen/c", "pull out", duration_s=2, first=True)
        pair = (b, c) if order == "bc" else (c, b)
        s.timeline = Sequential(Wait(1), a, Parallel(*pair), Wait(1))
        with pytest.raises(DiagnosticError) as e:
            s.to_wire()
        assert e.value.code == "CONDITIONING_CYCLE" and "gen/a" in str(e.value) and "gen/c" in str(e.value), order


@pytest.mark.parametrize("edge, offset", [("start", 0), ("end", -1)])
def test_the_own_span_refusal_names_a_remedy_that_builds(tmp_path, edge, offset) -> None:
    s = scene(tmp_path)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, first=s.frame("gen/v", edge, offset))
    said = str(e.value)
    assert "first=True" in said and "last=True" not in said  # a last frame alone is refused
    s.timeline = Sequential(Wait(1), s.video("gen/v", "p", duration_s=2, first=True))  # the remedy as worded
    s.to_wire()


def test_a_last_frame_inside_its_own_span_names_last_true(tmp_path) -> None:
    s = scene(tmp_path)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, first=True, last=s.frame("gen/v", "end", -1))
    assert "last=True" in str(e.value)
    s.timeline = Sequential(Wait(1), s.video("gen/v", "p", duration_s=2, first=True, last=True), Wait(1))
    s.to_wire()


def test_the_rings_rewrite_builds_where_dropping_one_frame_leaves_a_last_alone(tmp_path) -> None:
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2, first=s.frame("gen/b"), last=True)
    b = s.video("gen/b", "pull out", duration_s=2, first=s.frame("gen/a", "end", -1))
    s.timeline = Sequential(a, Wait(1), b)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert "rewrite gen/a" in said and "text-only" in said
    s2 = scene(tmp_path / "fixed")  # the rewrite as worded: gen/a takes nothing, gen/b keeps gen/a's frame
    a = s2.video("gen/a", "push in", duration_s=2)
    b = s2.video("gen/b", "pull out", duration_s=2, first=s2.frame("gen/a", "end", -1))
    s2.timeline = Sequential(a, Wait(1), b)
    s2.to_wire()


@pytest.mark.parametrize("role", ["first", "last"])
def test_a_frame_role_given_nothing_it_takes_names_dropping_it(tmp_path, role) -> None:
    s = scene(tmp_path)
    kw = {"first": True} if role == "last" else {}
    with pytest.raises(TypeError) as e:
        s.video("gen/v", "p", duration_s=2, **{**kw, role: 42})
    assert f"drop {role}=" in str(e.value) and "GeneratedVideo" not in str(e.value)
    s.timeline = s.video("gen/v", "p", duration_s=2)  # the remedy as worded, at the scene's start
    s.to_wire()


@pytest.mark.parametrize("role", ["first", "last"])
def test_false_for_a_frame_role_is_refused(tmp_path, role) -> None:
    s = scene(tmp_path)
    with pytest.raises(TypeError, match=rf"{role}=False.*None.*True"):
        s.video("gen/v", "p", duration_s=2, **{role: False})
    assert s.video("gen/v", "p", duration_s=2).request.get("conditioning") is None  # the remedy: omit it


def test_a_long_acyclic_chain_is_no_ring(tmp_path) -> None:
    import sys

    from palladion.generation.generation import _ring

    n = sys.getrecursionlimit() + 100
    edges = {f"gen/{k}": [(f"gen/{k + 1}", "x")] for k in range(n)}
    edges[f"gen/{n}"] = []
    assert _ring(edges) == []
    edges[f"gen/{n}"] = [("gen/0", "x")]
    assert len(_ring(edges)) == n + 1


# -- the second read of head B: a remedy that builds whatever the timeline ------------------------
def test_an_own_span_first_frame_names_dropping_it_and_its_last_which_builds_at_the_scenes_start(tmp_path) -> None:
    s = scene(tmp_path)
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, first=s.frame("gen/v", "start", 0), last=True)
    said = str(e.value)
    assert e.value.code == "CONDITIONING_CYCLE" and at(e.value, line) and s.requests == []
    assert "drop first= and last=" in said and "or, if" in said
    assert said.index("first=True") > said.index("or, if")  # first=True only under its prerequisite
    s.timeline = Sequential(s.video("gen/v", "p", duration_s=2), Wait(1))  # as worded; first=True is refused here
    s.to_wire()


def test_an_own_span_last_frame_names_dropping_it_which_builds_at_the_scenes_end(tmp_path) -> None:
    s = scene(tmp_path)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, first=True, last=s.frame("gen/v", "end", -1))
    said = str(e.value)
    assert "drop last=" in said and "first=" not in said.split("or, if")[0].replace("drop last=", "")
    s.timeline = Sequential(Wait(1), s.video("gen/v", "p", duration_s=2, first=True))  # last=True is refused here
    s.to_wire()


def test_an_own_span_reference_names_dropping_it_and_stays_a_reference(tmp_path) -> None:
    s = scene(tmp_path)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, references=(s.frame("gen/v", "start", 3), BLOB))
    said = str(e.value)
    assert e.value.code == "CONDITIONING_CYCLE" and "from references=" in said
    assert "references=scene.frame('gen/v', 'end', 0)" in said and "first=" not in said
    s.timeline = s.video("gen/v", "p", duration_s=2, references=(BLOB,))  # the remedy as worded
    s.to_wire()


def test_a_video_given_as_a_frame_is_c6s_refusal_at_the_line_and_hints_its_last_frame(tmp_path) -> None:
    s = scene(tmp_path)
    other = s.video("gen/other", "p", duration_s=2)
    for kw in ({"first": other}, {"first": True, "last": other}):
        line = here(2)
        with pytest.raises(DiagnosticError) as e:
            s.video("gen/v", "p", duration_s=2, **kw)
        said = str(e.value)
        role = "last" if "last" in kw else "first"
        assert e.value.code == "CONDITIONING_UNSUPPORTED" and at(e.value, line), kw
        assert f"drop {role}=" in said and "scene.frame('gen/other', 'end', -1)" in said, kw
        assert said.index("scene.frame") > said.index("or, if"), kw
    assert [r["id"] for r in s.requests] == ["gen/other"]
    s.timeline = s.video("gen/v", "p", duration_s=2)  # the remedy as worded
    s.to_wire()
    s2 = scene(tmp_path / "alt")  # the alternative, where its prerequisite holds (gen/other placed before it)
    other = s2.video("gen/other", "p", duration_s=2)
    s2.timeline = Sequential(other, s2.video("gen/v", "p", duration_s=2, first=s2.frame(other, "end", -1)))
    s2.to_wire()


def test_a_video_of_another_scene_is_refused_for_its_scene_before_any_frame_hint(tmp_path) -> None:
    s = scene(tmp_path)
    s.video("gen/x", "a local clip of the same id", duration_s=2)
    foreign = scene(tmp_path / "other").video("gen/x", "p", duration_s=2)
    for role, kw in (("first", {}), ("last", {"first": True})):
        with pytest.raises(ValueError) as e:
            s.video("gen/v", "p", duration_s=2, **{**kw, role: foreign})
        said = str(e.value)
        assert "another scene" in said and "scene.frame" not in said and f"drop {role}=" in said, role
    s.timeline = s.video("gen/v", "p", duration_s=2)  # the remedy as worded
    s.to_wire()


def test_a_reference_of_no_kind_or_another_scene_names_dropping_it(tmp_path) -> None:
    s = scene(tmp_path)
    other = scene(tmp_path / "other")
    with pytest.raises(TypeError, match="drop 42 from references="):
        s.video("gen/v", "p", duration_s=2, references=(42,))
    with pytest.raises(ValueError, match="another scene.*drop it from references="):
        s.video("gen/v", "p", duration_s=2, references=(other.image("gen/i", "p", model=IMAGE_MODEL),))
    with pytest.raises(ValueError, match="another scene.*drop first="):
        s.video("gen/v", "p", duration_s=2, first=other.frame(other.video("gen/o", "p", duration_s=2)))
    s.timeline = s.video("gen/v", "p", duration_s=2)  # the remedy as worded
    s.to_wire()


def test_a_last_frame_alone_names_dropping_it(tmp_path) -> None:
    s = scene(tmp_path)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, last=True)
    assert "drop last=" in str(e.value) and str(e.value).index("first=True") > str(e.value).index("or, if")
    s.timeline = s.video("gen/v", "p", duration_s=2)
    s.to_wire()


def test_the_compiles_refusals_name_dropping_the_input_which_builds(tmp_path) -> None:
    def unplaced(s, kw):  # an anchor not on the timeline
        later = s.video("gen/later", "p", duration_s=2)
        s.timeline = Sequential(Wait(1), s.video("gen/a", "p", duration_s=2, **kw(s, later)))

    def before(s, kw):  # a frame before the scene
        s.timeline = Sequential(s.video("gen/a", "p", duration_s=2, **kw), Wait(1))

    def after(s, kw):  # a frame after the scene
        s.timeline = Sequential(Wait(1), s.video("gen/a", "p", duration_s=2, **kw))

    for name, build, refused, worded, said in (
            ("unplaced", unplaced, lambda s, later: {"first": s.frame(later, "end", -1), "last": BLOB},
             lambda s, later: {}, "drop first= and last="),
            ("before", before, {"first": True}, {}, "drop first="),
            ("after", after, {"first": True, "last": True}, {"first": True}, "drop last=")):
        s = scene(tmp_path / name)
        build(s, refused)
        with pytest.raises(ValueError, match=said):
            s.to_wire()
        s = scene(tmp_path / f"{name}-fixed")
        build(s, worded)  # the remedy as worded, on the same timeline
        s.to_wire()


def test_a_ring_through_several_later_clips_rewrites_the_earliest_to_take_nothing_later(tmp_path) -> None:
    """The reviewer's overlapping case: A takes frames of B and of C, and each of them A's."""
    def build(s, a_refs):
        a = s.video("gen/a", "p", duration_s=2, references=a_refs(s))
        b = s.video("gen/b", "p", duration_s=2, first=s.frame("gen/a"))
        c = s.video("gen/c", "p", duration_s=2, first=s.frame("gen/a"))
        s.timeline = Sequential(a, b, c)
        return s

    s = build(scene(tmp_path), lambda s: (s.frame("gen/b"), s.frame("gen/c")))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert e.value.code == "CONDITIONING_CYCLE" and "rewrite gen/a" in said
    assert "scene.frame('gen/b', 'start', 0)" in said and "scene.frame('gen/c', 'start', 0)" in said
    assert "rewrite gen/b" not in said and "rewrite gen/c" not in said
    build(scene(tmp_path / "fixed"), lambda s: ()).to_wire()  # as worded: A text-only, B and C keep A's frame


def test_a_ring_rewrites_the_clip_earlier_on_the_timeline_not_the_first_declared(tmp_path) -> None:
    def build(s, a_kw):
        b = s.video("gen/b", "p", duration_s=2, first=s.frame("gen/a", "end", -1))  # declared first, placed later
        a = s.video("gen/a", "p", duration_s=2, **a_kw(s))
        s.timeline = Sequential(Wait(1), a, Wait(1), b, Wait(1))
        return s

    s = build(scene(tmp_path), lambda s: {"first": s.frame("gen/b"), "last": True})
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert "rewrite gen/a" in said and "rewrite gen/b" not in said and "last=" in said
    build(scene(tmp_path / "fixed"), lambda s: {}).to_wire()  # as worded: A text-only, B keeps A's last frame


def test_a_ring_of_unprovable_order_rewrites_by_declaration_and_says_so(tmp_path) -> None:
    def build(s, a_kw):
        a = s.video("gen/a", "p", duration_s=2, **a_kw(s))
        b = s.video("gen/b", "p", duration_s=2, first=s.frame("gen/a", "end", -1))
        s.timeline = Parallel(Sequential(Wait(1), a), Sequential(Wait(5), b))
        return s

    s = build(scene(tmp_path), lambda s: {"first": s.frame("gen/b", "start", 10)})
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert "declaration order" in said and "rewrite gen/a" in said
    build(scene(tmp_path / "fixed"), lambda s: {}).to_wire()


@pytest.mark.parametrize("order", ["bc", "cb"])
def test_a_frame_inside_a_clip_shows_the_siblings_that_start_with_it(tmp_path, order) -> None:
    """B and C start together after A and a Wait: A's first frame, B's frame 0, is C's too, so
    A waits on C, which waits on A."""
    def build(s, a_kw):
        a = s.video("gen/a", "p", duration_s=2, **a_kw(s))
        b = s.video("gen/b", "text only", duration_s=2)
        c = s.video("gen/c", "p", duration_s=2, first=s.frame("gen/a"))
        pair = (b, c) if order == "bc" else (c, b)
        s.timeline = Sequential(a, Wait(1), Parallel(*pair))
        return s

    s = build(scene(tmp_path), lambda s: {"first": s.frame("gen/b")})
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert e.value.code == "CONDITIONING_CYCLE" and "gen/c" in said and "rewrite gen/a" in said
    build(scene(tmp_path / "fixed"), lambda s: {}).to_wire()
