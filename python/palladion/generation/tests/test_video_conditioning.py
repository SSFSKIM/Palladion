"""A generated video's conditioning frames (C3 V3; C1's frame descriptor, anchor form; C6-D10):
`first=` and `last=` and `scene.frame(anchor, edge, offset)` write `render` sources whose
descriptor is `{"v": 1, "anchor", "edge", "offset"}` over the half-open span [start, end), so
`first=True` is (start, -1) and `last=True` is (end, 0). What the SDK can prove without the
solve it refuses at the author's line: a frame inside the requesting clip's own span, an
anchor that is no placed video, a frame off the scene's grid, and a ring of clips that
condition on each other (`CONDITIONING_CYCLE`); every other ring is C6's at materialize."""

from __future__ import annotations

import json
import re
from pathlib import Path

import pytest

from palladion import runner
from palladion.generation.tests.test_generation import BLOB, IMAGE_MODEL, here
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.core import depends_on, find_cycle
from palladion_materializer.formats import load_manifest, request_hash, validate_requests

NAME = "test_video_conditioning.py"


def scene(tmp_path: Path) -> Scene:
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    return s


def render(anchor: str, edge: str, offset: int) -> dict:
    return {"kind": "render", "frame": {"v": 1, "anchor": anchor, "edge": edge, "offset": offset}}


def at(e, line: int) -> bool:
    return (Path(e.file).name, e.line) == (NAME, line)


def remedied(said: str, kw: dict, asset_id: str | None = None) -> dict:
    """`kw` with what the refusal `said` says to drop (for `asset_id`'s part of a ring's) dropped:
    the remedy exactly as worded, read from the message itself."""
    text = said if asset_id is None else said.split(f"rewrite {asset_id}: ", 1)[1]
    m = re.search(r"drop (.*?)(?: \(|;|\.\s|\.$| Fix:|$)", text)
    assert m, said
    kw = dict(kw)
    for part in m.group(1).split(" and "):
        if part.endswith(" from references="):
            what = part.removesuffix(" from references=")
            refs = kw["references"] if isinstance(kw["references"], (tuple, list)) else (kw["references"],)
            hit = next(k for k, r in enumerate(refs) if what in (repr(r), repr(getattr(r, "asset_id", None))))
            kw["references"] = tuple(refs[:hit]) + tuple(refs[hit + 1:])  # one of equal references
        else:
            assert part.endswith("=") and part[:-1] in kw, (part, said)
            del kw[part[:-1]]
    return kw


def passes(s: Scene) -> None:
    """The scene passes what can still refuse it short of the materializer's frame source: the
    compile, C6's validator over its requests, and the manifest's ring check over its asset
    sources (the frames' edges need a built package's frame source)."""
    s.to_wire()
    validate_requests(s.requests)
    assert find_cycle(depends_on({"requests": s.requests})) is None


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
    assert "its own span" in str(e.value) and "or, if" not in str(e.value) and s.requests == []
    kw = remedied(str(e.value), {"first": s.frame("gen/clip", edge, offset)})
    s.timeline = s.video("gen/clip", "push in", duration_s=2, **kw)  # the remedy as worded, at the scene's start
    passes(s)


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
    said = str(e.value)
    assert f"{NAME}:{line_a}" in said and "Drop the conditioning inside the ring" in said and "or, if" not in said
    assert remedied(said, {"first": True, "last": True}, "gen/a") == {"first": True}
    assert remedied(said, {"first": True}, "gen/b") == {}
    passes(remedy(tmp_path / "fixed"))


def remedy(tmp_path: Path) -> Scene:
    """The ring's remedy as worded: A drops its last frame (B's first), B its first (A's last)."""
    s2 = scene(tmp_path)
    a = s2.video("gen/a", "push in", duration_s=2, first=True)
    b = s2.video("gen/b", "pull out", duration_s=2)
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
    with pytest.raises(ValueError, match="'gen/later', which is not on this scene's timeline: drop first=") as e:
        s2.to_wire()
    s3 = scene(tmp_path / "fixed")
    s3.video("gen/later", "push in", duration_s=2)
    s3.timeline = Sequential(Wait(1), s3.video("gen/a", "push in", duration_s=2, **remedied(
        str(e.value), {"first": s3.frame("gen/later", "end", -1)})))  # the remedy as worded
    passes(s3)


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
    for name, kw, said in (("start", {"first": True}, "before the scene's first frame"),
                           ("end", {"first": True, "last": True}, "after the scene's last frame")):
        s = scene(tmp_path / name)
        line = here()
        a = s.video("gen/a", "push in", duration_s=2, **kw)
        s.timeline = a if name == "start" else Sequential(Wait(1), Sequential(a))
        with pytest.raises(ValueError, match=rf"{NAME}:{line}: .*{said}") as e:
            s.to_wire()
        assert "or, if" not in str(e.value)
        fixed = scene(tmp_path / f"{name}-fixed")  # the remedy as worded, on the same timeline
        a = fixed.video("gen/a", "push in", duration_s=2, **remedied(str(e.value), kw))
        fixed.timeline = a if name == "start" else Sequential(Wait(1), Sequential(a))
        passes(fixed)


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


# -- the reads of head B: every remedy is the refused input dropped, applied as worded ---------------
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


OWN_SPAN = [  # (the arguments, the one inside the span); 2 s at 30 fps is frames [0, 60)
    ({"first": "own:start:0"}, "first"),
    ({"first": "own:end:-60", "last": BLOB}, "first"),
    ({"first": BLOB, "last": "own:end:-1"}, "last"),
    ({"references": ("own:start:3", BLOB)}, "references"),
]


def _own(s, kw):
    def one(v):
        if isinstance(v, str) and v.startswith("own:"):
            _, edge, offset = v.split(":")
            return s.frame("gen/v", edge, int(offset))
        return v
    return {k: tuple(one(x) for x in v) if isinstance(v, tuple) else one(v) for k, v in kw.items()}


@pytest.mark.parametrize("kw, role", OWN_SPAN, ids=[f"{r}-{i}" for i, (_, r) in enumerate(OWN_SPAN)])
def test_an_own_span_frame_names_dropping_it_which_passes_at_both_edges_of_the_scene(tmp_path, kw, role) -> None:
    s = scene(tmp_path)
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, **_own(s, kw))
    said = str(e.value)
    assert e.value.code == "CONDITIONING_CYCLE" and at(e.value, line) and s.requests == []
    assert "or, if" not in said and "True" not in said.split(" Fix:")[0]
    for where in ("alone", "start", "end"):  # the scene's edges, where a frame just outside the clip is refused
        fixed = scene(tmp_path / where)
        v = fixed.video("gen/v", "p", duration_s=2, **remedied(said, _own(fixed, kw)))
        fixed.timeline = {"alone": v, "start": Sequential(v, Wait(1)), "end": Sequential(Wait(1), v)}[where]
        passes(fixed)
    if role == "first" and "last" in kw:
        assert "drop first= and last=" in said


def test_a_video_given_as_a_frame_names_dropping_it(tmp_path) -> None:
    s = scene(tmp_path)
    other = s.video("gen/other", "p", duration_s=2)
    for kw in ({"first": other}, {"first": other, "last": BLOB}, {"first": BLOB, "last": other}):
        line = here(2)
        with pytest.raises(DiagnosticError) as e:
            s.video("gen/v", "p", duration_s=2, **kw)
        said = str(e.value)
        assert e.value.code == "CONDITIONING_UNSUPPORTED" and at(e.value, line), kw
        assert "or, if" not in said and "'end', -1" not in said, kw
        fixed = scene(tmp_path / str(len(kw)) / ("last" if kw.get("last") is other else "first"))
        o = fixed.video("gen/other", "p", duration_s=2)
        fixed.timeline = Sequential(o, fixed.video("gen/v", "p", duration_s=2, **remedied(
            said, {k: o if v is other else v for k, v in kw.items()})))  # as worded: first=BLOB stays for the last
        passes(fixed)
    assert [r["id"] for r in s.requests] == ["gen/other"]


def test_a_video_given_as_a_frame_that_waits_on_this_clip_names_only_the_drop(tmp_path) -> None:
    """`first=b` where B waits on A: a frame of B would ring, so the refusal offers none."""
    s = scene(tmp_path)
    b = s.video("gen/b", "p", duration_s=2, first=s.frame("gen/a", "end", -1))
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/a", "p", duration_s=2, first=b)
    said = str(e.value)
    assert "drop first=" in said and "or, if" not in said and "'end', -1" not in said
    a = s.video("gen/a", "p", duration_s=2, **remedied(said, {"first": b}))
    s.timeline = Sequential(Wait(1), a, b)
    passes(s)


def test_a_video_of_another_scene_is_refused_for_its_scene_with_the_drop(tmp_path) -> None:
    s = scene(tmp_path)
    s.video("gen/x", "a local clip of the same id", duration_s=2)
    foreign = scene(tmp_path / "other").video("gen/x", "p", duration_s=2)
    for kw in ({"first": foreign}, {"first": BLOB, "last": foreign}):
        with pytest.raises(ValueError) as e:
            s.video("gen/v", "p", duration_s=2, **kw)
        said = str(e.value)
        assert "another scene" in said and "scene.frame" not in said, kw
        fixed = scene(tmp_path / str(len(kw)))
        fixed.timeline = fixed.video("gen/v", "p", duration_s=2, **remedied(said, kw))
        passes(fixed)


def test_inputs_of_no_kind_or_of_another_scene_name_dropping_them(tmp_path) -> None:
    s = scene(tmp_path)
    other = scene(tmp_path / "other")
    cases = [
        (TypeError, {"first": 42}), (TypeError, {"first": BLOB, "last": 42}), (TypeError, {"references": (42, BLOB)}),
        (ValueError, {"references": (other.image("gen/i", "p", model=IMAGE_MODEL),)}),
        (ValueError, {"first": other.frame(other.video("gen/o", "p", duration_s=2)), "last": BLOB}),
    ]
    for n, (kind, kw) in enumerate(cases):
        with pytest.raises(kind) as e:
            s.video("gen/v", "p", duration_s=2, **kw)
        fixed = scene(tmp_path / str(n))
        fixed.timeline = fixed.video("gen/v", "p", duration_s=2, **remedied(str(e.value), kw))
        passes(fixed)


def test_a_bad_container_for_references_is_a_diagnostic_naming_the_drop(tmp_path) -> None:
    s = scene(tmp_path)
    for make in (lambda: s.video("gen/v", "p", duration_s=2, references=42),
                 lambda: s.image("gen/i", "p", model=IMAGE_MODEL, references=42)):
        with pytest.raises(DiagnosticError) as e:
            make()
        assert e.value.code == "MANIFEST_INVALID" and "drop references=" in str(e.value)
    assert s.requests == []
    s.timeline = s.video("gen/v", "p", duration_s=2, **remedied(str(e.value), {"references": 42}))
    passes(s)


@pytest.mark.parametrize("kw", [{"first": False}, {"first": False, "last": BLOB}, {"first": BLOB, "last": False},
                                {"last": False}])
def test_false_for_a_frame_role_names_the_drop_with_its_pair(tmp_path, kw) -> None:
    s = scene(tmp_path)
    with pytest.raises(TypeError, match="=False is no") as e:
        s.video("gen/v", "p", duration_s=2, **kw)
    fixed = remedied(str(e.value), kw)
    assert False not in fixed.values() and ("last" not in fixed or "first" in fixed)
    s.timeline = s.video("gen/v", "p", duration_s=2, **fixed)
    passes(s)


def test_the_validators_conditioning_refusals_name_the_argument_refused(tmp_path) -> None:
    s = scene(tmp_path)
    s.video("gen/t", "p", duration_s=2)
    cases = [
        ({"reference_video": s.frame("gen/t")}, "drop reference_video="),
        ({"last": True}, "drop last="),
        ({"first": BLOB, "references": (BLOB,)}, "drop references="),
        ({"references": (BLOB, BLOB, BLOB)}, "drop 'sha256:"),
    ]
    for n, (kw, said) in enumerate(cases):
        line = here(2)
        with pytest.raises(DiagnosticError) as e:
            s.video("gen/v", "p", duration_s=2, **kw)
        assert e.value.code == "CONDITIONING_UNSUPPORTED" and at(e.value, line) and said in str(e.value), kw
        fixed = scene(tmp_path / str(n))
        t = fixed.video("gen/t", "p", duration_s=2)
        fixed.timeline = Sequential(t, fixed.video("gen/v", "p", duration_s=2, **remedied(
            str(e.value), {k: fixed.frame("gen/t") if k == "reference_video" else v for k, v in kw.items()})))
        passes(fixed)


@pytest.mark.parametrize("kw, said", [
    ({"first": BLOB, "reference_video": BLOB}, "drop reference_video="),
    ({"first": BLOB, "references": (BLOB,), "reference_video": BLOB}, "drop references= and reference_video="),
    ({"references": (BLOB,), "reference_video": BLOB}, "drop reference_video="),
])
def test_a_reference_combination_refusal_names_the_arguments_given(tmp_path, kw, said) -> None:
    s = scene(tmp_path)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=2, **kw)
    assert e.value.code == "CONDITIONING_UNSUPPORTED" and said in str(e.value)
    s.timeline = s.video("gen/v", "p", duration_s=2, **remedied(str(e.value), kw))  # the remedy as worded
    passes(s)


def test_references_may_be_any_iterable(tmp_path) -> None:
    s = scene(tmp_path)
    a = s.video("gen/a", "p", duration_s=2, references=iter([BLOB]))
    b = s.video("gen/b", "p", duration_s=2, references=(r for r in [BLOB, BLOB]))
    assert [len(v.request["conditioning"]) for v in (a, b)] == [1, 2]
    s.timeline = Sequential(a, b)
    passes(s)


def test_the_compiles_refusals_name_dropping_the_input_which_passes(tmp_path) -> None:
    def unplaced(s, kw):  # an anchor not on the timeline
        s.video("gen/later", "p", duration_s=2)
        s.timeline = Sequential(Wait(1), s.video("gen/a", "p", duration_s=2, **kw))

    def before(s, kw):  # a frame before the scene
        s.timeline = Sequential(s.video("gen/a", "p", duration_s=2, **kw), Wait(1))

    def after(s, kw):  # a frame after the scene
        s.timeline = Sequential(Wait(1), s.video("gen/a", "p", duration_s=2, **kw))

    for name, build, kw in (
            ("unplaced", unplaced, lambda s: {"first": s.frame("gen/later", "end", -1), "last": BLOB}),
            ("before", before, lambda s: {"first": True}),
            ("before-60", before, lambda s: {"first": s.frame("gen/a", "start", -60), "last": BLOB}),
            ("after", after, lambda s: {"first": True, "last": True})):
        s = scene(tmp_path / name)
        build(s, kw(s))
        with pytest.raises(ValueError, match="drop ") as e:
            s.to_wire()
        assert "or, if" not in str(e.value), name
        fixed = scene(tmp_path / f"{name}-fixed")
        build(fixed, remedied(str(e.value), kw(fixed)))  # the remedy as worded, on the same timeline
        passes(fixed)


RINGS = {
    "overlapping": ({"gen/a": lambda s: {"references": (s.frame("gen/b"), s.frame("gen/c"))},
                     "gen/b": lambda s: {"first": s.frame("gen/a")},
                     "gen/c": lambda s: {"first": s.frame("gen/a")}},
                    lambda m: Sequential(m["gen/a"], m["gen/b"], m["gen/c"])),
    "declared later, placed first": ({"gen/b": lambda s: {"first": s.frame("gen/a", "end", -1)},
                                      "gen/a": lambda s: {"first": s.frame("gen/b"), "last": True}},
                                     lambda m: Sequential(Wait(1), m["gen/a"], Wait(1), m["gen/b"], Wait(1))),
    "unprovable order": ({"gen/a": lambda s: {"first": s.frame("gen/b", "start", 10)},
                          "gen/b": lambda s: {"first": s.frame("gen/a", "end", -1)}},
                         lambda m: Parallel(Sequential(Wait(1), m["gen/a"]), Sequential(Wait(5), m["gen/b"]))),
    "a last left alone": ({"gen/a": lambda s: {"first": s.frame("gen/b"), "last": True},
                           "gen/b": lambda s: {"first": s.frame("gen/a", "end", -1)}},
                          lambda m: Sequential(m["gen/a"], Wait(1), m["gen/b"])),
    "itself, through a sibling": ({"gen/a": lambda s: {"first": s.frame("gen/b")},
                                   "gen/b": lambda s: {}},
                                  lambda m: Parallel(m["gen/a"], m["gen/b"])),
    "a sibling of the anchor": ({"gen/a": lambda s: {"first": s.frame("gen/b")},
                                 "gen/b": lambda s: {},
                                 "gen/c": lambda s: {"first": s.frame("gen/a")}},
                                lambda m: Sequential(m["gen/a"], Wait(1), Parallel(m["gen/b"], m["gen/c"]))),
    "through an asset": ({"gen/b": lambda s: {"first": s.frame("gen/a", "end", -1)},
                          "gen/a": lambda s: {"reference_video": "gen/b"}},
                         lambda m: Sequential(Wait(1), m["gen/a"], m["gen/b"])),
}


@pytest.mark.parametrize("name", list(RINGS))
def test_a_rings_remedy_drops_every_input_taken_inside_it_and_passes(tmp_path, name) -> None:
    decls, timeline = RINGS[name]
    s = scene(tmp_path)
    made = {}
    for aid, kw in decls.items():
        kw = kw(s)
        if kw.get("reference_video") in made:
            kw["reference_video"] = made[kw["reference_video"]]
        made[aid] = s.video(aid, "p", duration_s=2, **kw)
    s.timeline = timeline(made)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert e.value.code == "CONDITIONING_CYCLE" and "Drop the conditioning inside the ring" in said
    assert said.split(" Fix:")[0].endswith("Conditioning forward inside the ring is then yours to re-add.")
    assert "or, if" not in said and "Condition forward" not in said and "move the frame" not in said.lower()

    fixed_videos: dict = {}
    fixed = scene(tmp_path / "fixed")
    for aid, mk in decls.items():
        kw = mk(fixed)
        if kw.get("reference_video") in fixed_videos:
            kw["reference_video"] = fixed_videos[kw["reference_video"]]
        if f"rewrite {aid}:" in said:
            kw = remedied(said, kw, aid)
        fixed_videos[aid] = fixed.video(aid, "p", duration_s=2, **kw)
    fixed.timeline = timeline(fixed_videos)
    passes(fixed)


def test_a_ring_through_a_reference_video_drops_it(tmp_path) -> None:
    """A takes B's output as its reference video, and B takes A's last frame."""
    s = scene(tmp_path)
    b = s.video("gen/b", "p", duration_s=2, first=s.frame("gen/a", "end", -1))
    a = s.video("gen/a", "p", duration_s=2, reference_video=b)
    s.timeline = Sequential(Wait(1), a, b)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert "rewrite gen/a: drop reference_video=" in said and "rewrite gen/b: drop first=" in said
    # the remedy as worded is applied and passed in RINGS["through an asset"]


def test_a_ring_through_an_image_drops_the_images_reference(tmp_path) -> None:
    """The image takes a frame of the video, and the video takes the image as its first frame."""
    def build(s, image_kw, video_kw):
        i = s.image("gen/i", "p", model=IMAGE_MODEL, **image_kw(s))
        s.timeline = Sequential(Wait(1), s.video("gen/v", "p", duration_s=2, **video_kw(i)), Wait(1))
        return s

    image_kw = lambda s: {"references": (s.frame("gen/v", "end", -1),)}  # noqa: E731
    video_kw = lambda i: {"first": i}  # noqa: E731
    s = build(scene(tmp_path), image_kw, video_kw)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert e.value.code == "CONDITIONING_CYCLE"
    assert "rewrite gen/i: drop scene.frame('gen/v', 'end', -1) from references=" in said
    passes(build(scene(tmp_path / "fixed"), lambda s: remedied(said, image_kw(s), "gen/i"),
                 lambda i: remedied(said, video_kw(i), "gen/v")))


def test_the_overlapping_ring_drops_both_of_as_frames_and_keeps_nothing_inside(tmp_path) -> None:
    decls, timeline = RINGS["overlapping"]
    s = scene(tmp_path)
    made = {aid: s.video(aid, "p", duration_s=2, **kw(s)) for aid, kw in decls.items()}
    s.timeline = timeline(made)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert "scene.frame('gen/b', 'start', 0) from references=" in said
    assert "scene.frame('gen/c', 'start', 0) from references=" in said
    assert "rewrite gen/b: drop first=" in said and "rewrite gen/c: drop first=" in said


def test_a_long_acyclic_chain_is_no_ring(tmp_path) -> None:
    import sys

    from palladion.generation.generation import _ring

    n = sys.getrecursionlimit() + 100
    edges = {f"gen/{k}": [(f"gen/{k + 1}", "x")] for k in range(n)}
    edges[f"gen/{n}"] = []
    assert _ring(edges) == []
    edges[f"gen/{n}"] = [("gen/0", "x")]
    assert len(_ring(edges)) == n + 1
