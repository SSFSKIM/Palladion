"""A generated video writes its record into the package (C3 V3 over V1's `Scene.generated_clip`;
package.fbs `GeneratedClip`): one per video on the timeline, keyed by its asset id, on its own
leaf, with its declared length, and its blob (role generated-video) when the lock binds it.
Bound or not, the timing is the same; the engine's refusals of a clip's key, which report a
clip index, are met first at the author's line."""

from __future__ import annotations

import json
from pathlib import Path

import pytest
from flatbuffers import number_types as N

from palladion.core.timing import FLICKS_PER_SECOND
from palladion.core.tests.test_paints import kind_of
from palladion.generation.tests.test_generation import BLOB, IMAGE_MODEL, _bind, _request, here
from palladion.ir import schema_fb as fb
from palladion.ir.container import read
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.ingest import UNTAGGED_COLOUR

NONE = 0xFFFFFFFF


def scene(tmp_path: Path) -> Scene:
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    return s


def package(s: Scene):
    pkg = fb.ScenePackage.GetRootAs(read(s.to_wire()).ir)
    comp = pkg.Composition()
    return pkg, comp, [comp.Generated(i) for i in range(comp.GeneratedLength())]


def timing(comp) -> list[tuple]:
    t = comp.Timing()
    out = []
    for i in range(t.IntervalsLength()):
        iv = t.Intervals(i)
        if iv.Label() == b"presence":  # one for each node of a picture, which a clip and a plate have not alike
            continue
        out.append((iv.Min(), iv.Preferred(), iv.Max(), iv.Weight(), iv.Group(),
                    tuple(iv.Children(j) for j in range(iv.ChildrenLength()))))
    return out


def blobs(pkg) -> list[tuple[str, int, str]]:
    return [("sha256:" + bytes(b.Digest().Bytes(j) for j in range(32)).hex(), b.Size(), (b.Role() or b"").decode())
            for b in (pkg.Blobs(i) for i in range(pkg.BlobsLength()))]


def two_videos(tmp_path: Path, *, bind: bool):
    """Two videos in a Sequential, the first bound when `bind` (its entry written first)."""
    s = scene(tmp_path)
    entry = None
    if bind:
        entry = _bind(s, s.blob_store, _request("video", "gen/intro", "draft", prompt="push in", duration_s=5),
                      tier="draft", rendition={"resolution": "480p"})
    intro = s.video("gen/intro", "push in", duration_s=5)
    outro = s.video("gen/outro", "pull out", duration_s=3)
    s.timeline = Sequential(Wait(1, key="before"), intro, outro)
    return s, intro, outro, entry


def test_a_bound_and_an_unbound_video_write_their_records_with_the_same_timing(tmp_path) -> None:
    s, intro, outro, entry = two_videos(tmp_path / "bound", bind=True)
    u, _, _, _ = two_videos(tmp_path / "unbound", bind=False)
    assert intro.bound and not outro.bound
    pkg, comp, clips = package(s)
    upkg, ucomp, uclips = package(u)
    assert timing(comp) == timing(ucomp)  # binding moves nothing
    for got in (clips, uclips):
        assert [(c.Key(), c.Duration()) for c in got] == [(b"gen/intro", 5 * FLICKS_PER_SECOND),
                                                          (b"gen/outro", 3 * FLICKS_PER_SECOND)]
    assert [c.Interval() for c in clips] == [c.Interval() for c in uclips]
    t = comp.Timing()
    for c, seconds in zip(clips, (5, 3)):
        iv = t.Intervals(c.Interval())
        assert (iv.Min(), iv.Preferred(), iv.Max(), iv.Group()) == (seconds * FLICKS_PER_SECOND,) * 3 + (
            fb.IntervalGroup.Leaf,)
    assert clips[0].File() is not None and clips[1].File() is None
    assert [c.File() for c in uclips] == [None, None]
    assert s.to_wire() == s.to_wire()  # a compile writes its records afresh, never twice


def test_a_bound_video_states_what_its_file_is_and_what_it_was_conditioned_on(tmp_path) -> None:
    s = scene(tmp_path)
    pin = "sha256:" + "5c" * 32
    _bind(s, s.blob_store, _request("video", "gen/clip", "draft", prompt="push in", duration_s=5), tier="draft",
          rendition={"resolution": "480p"},
          media={"container": "mp4", "codec": "h264", "width": 854, "height": 480, "frame_rate": [30, 1], "frames": 150,
                 "duration_flicks": 5 * FLICKS_PER_SECOND, "colour": {**UNTAGGED_COLOUR, "tagged": False},
                 "audio": {"codec": "aac", "sample_rate": 44100, "channels": 2}})
    s.timeline = s.video("gen/clip", "push in", duration_s=5)
    pkg, _, [clip] = package(s)
    f = clip.File()
    assert (f.Frames(), f.Rate().Num(), f.Rate().Den(), f.Width(), f.Height(), f.Sound()) == (150, 30, 1, 854, 480, True)
    assert (f.Primaries(), f.Transfer(), f.Matrix(), f.ChromaLocation(), f.FullRange()) == (1, 13, 6, 1, False)
    assert (clip.First(), clip.Last(), clip.Interpolated()) == (NONE, NONE, None)
    video = s._declared[0]
    video.entry = {**video.entry, "conditioning": [{"role": "last_frame", "kind": "render", "key": "k", "blob": pin}]}
    pkg, _, [clip] = package(s)
    assert clip.First() == NONE and blobs(pkg)[clip.Last()] == (pin, 0, "conditioning-frame")


@pytest.mark.parametrize("media,why", [
    ({"irregular": ["a variable frame rate"]}, "the file has a variable frame rate"),
    ({"colour": {**UNTAGGED_COLOUR, "transfer": "smpte428"}}, "its transfer, 'smpte428', is not one of bt709"),
    ({"colour": {**UNTAGGED_COLOUR, "matrix": "gbr"}}, "its matrix, 'gbr', is not one of"),
    ({"pix_fmt": "yuva444p10le"}, "the file has an alpha"),
])
def test_a_file_the_engine_cannot_decode_is_refused_at_the_videos_line(tmp_path, media, why) -> None:
    s = scene(tmp_path)
    _bind(s, s.blob_store, _request("video", "gen/clip", "draft", prompt="push in", duration_s=5), tier="draft",
          rendition={"resolution": "480p"},
          media={"container": "mp4", "codec": "h264", "width": 854, "height": 480, "frame_rate": [30, 1], "frames": 150,
                 "duration_flicks": 5 * FLICKS_PER_SECOND, "audio": None, **media})
    line = here(1)
    s.timeline = s.video("gen/clip", "push in", duration_s=5)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert (e.value.code, e.value.line) == ("CLIP_NOT_READABLE", line)
    assert "gen/clip" in str(e.value) and why in str(e.value)


def drawn(s: Scene) -> list[tuple]:
    """(its paint, the node of what it paints) of each picture in the scene's wire."""
    _, comp, _ = package(s)
    nodes = [comp.Nodes(i) for i in range(comp.NodesLength())]
    return [(kind_of(n, fb.ImagePaint), nodes[n.Parent()]) for n in nodes if n.KindType() == fb.NodeKind.ImagePaint], nodes


def test_a_video_fills_the_frame_while_it_plays_and_its_plate_until_it_is_bound(tmp_path) -> None:
    s, intro, outro, _ = two_videos(tmp_path, bind=True)
    [(clip, _), (plate, _)], nodes = drawn(s)
    assert clip.Data() is None and plate.Footage() == NONE
    footage = kind_of(nodes[clip.Footage()], fb.Footage)
    assert (footage.Clip(), footage.File()) == (0, None)
    stated = [nodes[clip.Footage()].Properties(i).Id() for i in range(nodes[clip.Footage()].PropertiesLength())]
    assert fb.PropertyId.SampleTime not in stated  # the slot's own clock
    assert outro.mobject.node.fill_paint.node.pixels.shape == (360, 640, 4)
    assert intro.introduces() == intro.removes() == (intro.mobject,)


def test_a_wider_video_covers_the_frame_and_is_cut_at_its_sides(tmp_path) -> None:
    s = scene(tmp_path)
    wide, high = s.core.frame_size
    v = s.video("gen/tall", "a tower", duration_s=2, aspect=[9, 16])
    a, _, _, d, x, y = v.mobject.node.fill_paint.place
    assert a == pytest.approx(wide) and d == pytest.approx(wide * 16 / 9, rel=.01) and (x, y) == pytest.approx((-a / 2, -d / 2))


def test_a_video_fills_the_frame_wherever_the_camera_has_it(pld_ir, tmp_path) -> None:
    from palladion import Dot

    s = scene(tmp_path)
    v, dot = s.video("gen/clip", "push in", duration_s=2), Dot()
    s.camera.frame.set_width(7).move_to([1, 2, 0])
    s.add(dot)
    s.play(v)
    s.play(s.camera.frame.animate.scale(.5))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_an_entry_from_before_with_a_range_alone_still_binds() -> None:
    from palladion.generation.generation import clip_media

    old = {"matrix": "unknown", "range": "full", "transfer": "srgb", "primaries": "bt709", "tagged": True}
    media = clip_media({"width": 2, "height": 2, "frame_rate": [30, 1], "frames": 1, "colour": old, "audio": None})
    assert (media.matrix, media.full_range, media.chroma_location) == (6, True, 0)


def test_the_bound_videos_blob_is_in_the_blob_table_as_a_generated_video(tmp_path) -> None:
    s, intro, _, entry = two_videos(tmp_path, bind=True)
    pkg, _, clips = package(s)
    table = blobs(pkg)
    assert table[clips[0].File().Blob()] == (entry["blob"], entry["size"], "generated-video") == (intro.blob,
                                                                                           entry["size"],
                                                                                           "generated-video")
    assert len(table) == 1  # the unbound one names none (its plate is the player's, not the package's)


def test_pld_ir_builds_a_scene_with_a_bound_video_and_an_unbound_one(pld_ir, tmp_path) -> None:
    s, _, _, _ = two_videos(tmp_path, bind=True)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = {label: (a, b) for label, a, b in pld_ir.spans()}
    assert got["before"] == (0, 30) and got["gen/intro"] == (30, 180) and got["gen/outro"] == (180, 270)


def test_a_video_whose_length_is_off_the_grid_builds_on_its_rounded_leaf(pld_ir, tmp_path) -> None:
    """At 24000/1001 fps five seconds is not whole frames: the record carries the declared
    length and the leaf its rounding up, which is what the engine checks."""
    from fractions import Fraction

    s = Scene(fps=Fraction(24000, 1001))
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    vid = s.video("gen/clip", "push in", duration_s=5)
    s.timeline = Parallel(vid, Wait(1, key="bed"))
    _, comp, [clip] = package(s)
    assert clip.Duration() == 5 * FLICKS_PER_SECOND
    assert comp.Timing().Intervals(clip.Interval()).Min() > clip.Duration()
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_a_duplicate_asset_id_is_refused_at_the_authors_line_and_its_remedy_builds(tmp_path) -> None:
    s = scene(tmp_path)
    first = s.video("gen/clip", "push in", duration_s=2)
    line = here(2)
    with pytest.raises(DiagnosticError, match="declared twice") as e:
        s.video("gen/clip", "pull out", duration_s=2)
    assert (e.value.code, Path(e.value.file).name, e.value.line) == ("MANIFEST_INVALID", "test_video_record.py",
                                                                    line)
    assert "give each its own id" in str(e.value)
    second = s.video("gen/clip-2", "pull out", duration_s=2)  # the remedy
    s.timeline = Sequential(first, second)
    _, _, clips = package(s)
    assert [c.Key() for c in clips] == [b"gen/clip", b"gen/clip-2"]


def _vectors():
    """V1's shared vectors of C6's asset id grammar (cpp/ir/tests/data/asset_ids.txt), read by the
    materializer's own reader of them, which the engine's copy of the rule is held to as well."""
    import importlib.util

    path = Path(__file__).resolve().parents[3] / "palladion_materializer" / "tests" / "test_asset_id_vectors.py"
    spec = importlib.util.spec_from_file_location("_asset_id_vectors", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.vectors()


VECTORS = _vectors()
ACCEPTED = [asset_id for _, accept, asset_id, _ in VECTORS if accept]
REFUSED = [(line, asset_id, reason) for line, accept, asset_id, reason in VECTORS if not accept]


@pytest.mark.parametrize("vector, asset_id, reason", REFUSED, ids=[f"line{v[0]}" for v in REFUSED])
def test_a_malformed_asset_id_is_refused_at_the_authors_line_and_its_remedy_builds(tmp_path, vector, asset_id,
                                                                                   reason) -> None:
    s = scene(tmp_path)
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        s.video(asset_id, "push in", duration_s=2)
    assert (e.value.code, Path(e.value.file).name, e.value.line) == ("MANIFEST_INVALID", "test_video_record.py",
                                                                    line), f"asset_ids.txt line {vector}: {reason}"
    assert "an asset id is one or more '/'-separated segments" in str(e.value) and s.requests == []
    good = ACCEPTED[vector % len(ACCEPTED)]  # the remedy: an id the grammar names
    s.timeline = s.video(good, "push in", duration_s=2)
    _, _, [clip] = package(s)
    assert clip.Key() == good.encode()


def test_pld_ir_builds_every_accepted_id(pld_ir, tmp_path) -> None:
    """The engine's grammar and uniqueness check accept every id the vectors accept, as the
    declaration did: what the author's line lets through, the build takes."""
    s = scene(tmp_path)
    s.timeline = Sequential(*(s.video(a, "push in", duration_s=2) for a in ACCEPTED))
    _, _, clips = package(s)
    assert [c.Key() for c in clips] == [a.encode() for a in ACCEPTED]
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_a_scene_without_a_video_writes_no_generated_member(tmp_path) -> None:
    """No video on the timeline, no field: Composition's vtable ends at layout_poses (id 9), as
    before the member existed. An image is a handle, and a video declared but not placed has
    no leaf: neither writes a record."""
    s = scene(tmp_path)
    s.image("gen/sky", "a nebula", model=IMAGE_MODEL)
    s.video("gen/unplaced", "push in", duration_s=2)
    s.timeline = Wait(1, key="only")
    _, comp, clips = package(s)
    assert clips == [] and comp.GeneratedIsNone()
    tab = comp._tab
    assert tab.Get(N.VOffsetTFlags, tab.Pos - tab.Get(N.SOffsetTFlags, tab.Pos)) <= 4 + 2 * 10


def test_records_are_in_declaration_order_each_on_its_own_interval(tmp_path) -> None:
    """Composition.generated is in `scene.video()` call order, whatever order the timeline
    plays them in; each record keeps the interval its clip is placed on."""
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2)
    b = s.video("gen/b", "pull out", duration_s=3)
    s.timeline = Sequential(b, a)
    _, comp, clips = package(s)
    assert [c.Key() for c in clips] == [b"gen/a", b"gen/b"]
    t = comp.Timing()
    assert [t.Intervals(c.Interval()).Min() for c in clips] == [2 * FLICKS_PER_SECOND, 3 * FLICKS_PER_SECOND]


def test_pld_ir_solves_records_in_declaration_order_on_their_own_spans(pld_ir, tmp_path) -> None:
    s = scene(tmp_path)
    a = s.video("gen/a", "push in", duration_s=2)
    b = s.video("gen/b", "pull out", duration_s=3)
    s.timeline = Sequential(b, a)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = {label: (lo, hi) for label, lo, hi in pld_ir.spans()}
    assert got["gen/b"] == (0, 90) and got["gen/a"] == (90, 150)  # b's interval first in time


def test_a_second_placement_of_one_asset_is_refused_at_its_line_and_its_remedy_builds(tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2)
    line = here()
    again = vid.copy()
    s.timeline = Sequential(vid, again)
    with pytest.raises(DiagnosticError, match=rf"test_video_record\.py:{line}: GENERATED_CLIP_PLACED_TWICE: "
                       "video 'gen/clip' is placed twice") as e:
        s.to_wire()
    assert (e.value.code, Path(e.value.file).name, e.value.line) == ("GENERATED_CLIP_PLACED_TWICE",
                                                                    "test_video_record.py", line)
    assert "scene.video('gen/clip-2', ...)" in str(e.value)
    second = s.video("gen/clip-2", "push in", duration_s=2)  # the remedy
    s.timeline = Sequential(vid, second)
    _, _, clips = package(s)
    assert [c.Key() for c in clips] == [b"gen/clip", b"gen/clip-2"]


def test_the_suggested_id_is_unused_and_meets_the_grammar(tmp_path) -> None:
    from palladion_materializer.formats._check import ID_MAX

    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2)
    s.video("gen/clip-2", "push in", duration_s=2)  # taken
    s.timeline = Sequential(vid, vid.copy())
    with pytest.raises(DiagnosticError, match=r"scene\.video\('gen/clip-3', \.\.\.\)"):
        s.to_wire()
    s.timeline = Sequential(vid, s.video("gen/clip-3", "push in", duration_s=2))  # the remedy
    package(s)

    long = "gen/" + "c" * 195  # 199 characters: '-2' would make 201
    s2 = scene(tmp_path / "long")
    vid = s2.video(long, "push in", duration_s=2)
    s2.timeline = Sequential(vid, vid.copy())
    with pytest.raises(DiagnosticError) as e:
        s2.to_wire()
    suggested = str(e.value).split("scene.video('")[1].split("'")[0]
    assert len(suggested) <= ID_MAX and suggested != long and suggested.endswith("-2")
    s2.timeline = Sequential(vid, s2.video(suggested, "push in", duration_s=2))  # the remedy builds
    package(s2)


def test_a_video_constructed_directly_writes_its_record(tmp_path) -> None:
    """`GeneratedVideo(scene, ...)` declares as `scene.video(...)` does: its request is the
    scene's, its id is unique in it, and placed, it writes its record."""
    from palladion.generation import GeneratedVideo

    s = scene(tmp_path)
    vid = GeneratedVideo(s, "gen/direct", "push in", duration_s=2)
    assert [r["id"] for r in s.requests] == ["gen/direct"] and s.generated == [vid]
    with pytest.raises(DiagnosticError, match="declared twice"):
        GeneratedVideo(s, "gen/direct", "pull out", duration_s=2)
    s.timeline = Sequential(Wait(1), vid)
    _, _, [clip] = package(s)
    assert clip.Key() == b"gen/direct"


def test_a_video_placed_twice_is_the_failed_runs_report(tmp_path) -> None:
    import json

    from palladion import runner

    (tmp_path / ".git").mkdir()  # a project: the runner writes its request manifest first
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))
    s = scene(tmp_path)
    s.lock_dir = tmp_path / "probe.lock"  # the script's own, beside it
    vid = s.video("gen/clip", "push in", duration_s=2)
    line = here()
    s.timeline = Sequential(vid, vid.copy())
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    d = json.loads((out / "report.json").read_text())["diagnostic"]
    assert d["code"] == "GENERATED_CLIP_PLACED_TWICE" and "scene.video('gen/clip-2', ...)" in d["message"], d
    assert (Path(d["file"]).name, d["line"]) == ("test_video_record.py", line), d


def test_the_same_handle_placed_twice_is_the_failed_runs_report(tmp_path) -> None:
    import json

    from palladion import runner

    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))
    s = scene(tmp_path)
    s.lock_dir = tmp_path / "probe.lock"
    vid = s.video("gen/clip", "push in", duration_s=2)
    s.video("gen/clip-2", "push in", duration_s=2)  # taken: the remedy names the next
    line = here()
    s.timeline = Sequential(Wait(1), Sequential(vid, vid))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert (e.value.code, Path(e.value.file).name, e.value.line) == ("GENERATED_CLIP_PLACED_TWICE",
                                                                    "test_video_record.py", line)
    assert "scene.video('gen/clip-3', ...)" in str(e.value)
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    d = json.loads((out / "report.json").read_text())["diagnostic"]
    assert d["code"] == "GENERATED_CLIP_PLACED_TWICE" and (Path(d["file"]).name, d["line"]) == (
        "test_video_record.py", line), d
    s.timeline = Sequential(vid, s.video("gen/clip-3", "push in", duration_s=2))  # the remedy
    package(s)


def test_a_construction_that_fails_declares_nothing_and_the_id_is_free_again(tmp_path) -> None:
    from palladion.generation import GeneratedVideo

    class PerFrame(GeneratedVideo):
        def interpolate_mobject(self, alpha):  # a Manim per-frame hook: refused by Animation
            pass

    s = scene(tmp_path)
    with pytest.raises(Exception):
        PerFrame(s, "gen/clip", "push in", duration_s=2)
    assert s.requests == [] and s.generated == []
    vid = GeneratedVideo(s, "gen/clip", "push in", duration_s=2)  # the retry under the same id
    assert s.generated == [vid]


@pytest.mark.parametrize("verb", ["image", "video"])
def test_a_duplicate_id_is_refused_before_anything_else_is_checked(tmp_path, verb) -> None:
    s = scene(tmp_path)
    s.image("gen/x", "a still", model=IMAGE_MODEL)
    kw = {"model": IMAGE_MODEL} if verb == "image" else {"duration_s": 2}
    with pytest.raises(DiagnosticError, match="declared twice"):
        getattr(s, verb)("gen/x", "p", references=(42,), **kw)  # a bad reference too: the duplicate wins
    getattr(s, verb)("gen/y", "p", **kw)  # the remedy: its own id


def test_a_copy_placed_instead_of_its_original_writes_the_one_record(tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2)
    s.timeline = Sequential(Wait(1, key="before"), vid.copy())
    _, comp, [clip] = package(s)
    assert clip.Key() == b"gen/clip" and comp.Timing().Intervals(clip.Interval()).Min() == 2 * FLICKS_PER_SECOND


def _state(s: Scene) -> dict:
    """Every attribute of the scene object (a list by its members' identity), and its requests.
    The blob store's files are outside the property: an empty `tmp/` or an orphan placeholder
    under its own digest is inert in a content-addressed store, and a regular file where the
    store keeps a directory is a damaged store, not a refusal to make graceful."""
    out = {k: tuple(map(id, v)) if isinstance(v, list) else v for k, v in vars(s).items()}
    out["requests"] = json.dumps(s.requests, sort_keys=True)
    return out


def _refusals():
    """(name, how) of every refusal a declaration can raise, for videos and images, each
    `how(scene, other)` raising; `other` is a second scene for the foreign cases."""
    from palladion.generation import GeneratedVideo

    class PerFrame(GeneratedVideo):
        def interpolate_mobject(self, alpha):
            pass

    v = dict(duration_s=2)
    i = dict(model=IMAGE_MODEL)
    return [
        ("video: duplicate id, good references", lambda s, o: s.video("gen/taken", "p", references=(BLOB,), **v)),
        ("video: duplicate id, bad references", lambda s, o: s.video("gen/taken", "p", references=(42,), **v)),
        ("image: duplicate id, good references", lambda s, o: s.image("gen/taken", "p", references=(BLOB,), **i)),
        ("image: duplicate id, bad references", lambda s, o: s.image("gen/taken", "p", references=(42,), **i)),
        ("video: a reference of no kind", lambda s, o: s.video("gen/v", "p", references=(42,), **v)),
        ("video: a reference video of no kind", lambda s, o: s.video("gen/v", "p", reference_video=42, **v)),
        ("image: a reference of no kind", lambda s, o: s.image("gen/i", "p", references=(42,), **i)),
        ("video: a reference of another scene", lambda s, o: s.video("gen/v", "p", references=(o.image(
            "gen/o", "p", **i),), **v)),
        ("image: a reference of another scene", lambda s, o: s.image("gen/i", "p", references=(o.image(
            "gen/o2", "p", **i),), **i)),
        ("video: a spec field given twice", lambda s, o: s.video("gen/v", "p", provider="x", **v)),
        ("image: a spec field given twice", lambda s, o: s.image("gen/i", "p", prompt="x", **i)),
        ("video: a duration C6 refuses", lambda s, o: s.video("gen/v", "p", duration_s=31)),
        ("video: a duration of no number", lambda s, o: s.video("gen/v", "p", duration_s="5")),
        ("video: a tier C6 refuses", lambda s, o: s.video("gen/v", "p", tier="preview", **v)),
        ("image: a quality C6 refuses", lambda s, o: s.image("gen/i", "p", quality="ultra", **i)),
        ("video: an image as reference video", lambda s, o: s.video("gen/v", "p", reference_video=s.generated[0],
                                                                     **v)),
        ("video: a malformed id", lambda s, o: s.video("Gen/V", "p", **v)),
        ("image: a malformed id", lambda s, o: s.image("Gen/I", "p", **i)),
        ("video: a subclass Animation refuses", lambda s, o: PerFrame(s, "gen/v", "p", **v)),
        ("video: a negative duration", lambda s, o: s.video("gen/v", "p", duration_s=-2)),
        ("video: a prompt UTF-8 cannot encode", lambda s, o: s.video("gen/v", "a \ud800 b", **v)),
        ("image: a prompt UTF-8 cannot encode", lambda s, o: s.image("gen/i", "a \ud800 b", **i)),
        ("image: an extra keyword UTF-8 cannot encode", lambda s, o: s.image("gen/i", "p", style="\udfff", **i)),
    ]


@pytest.mark.parametrize("name, how", _refusals(), ids=[r[0] for r in _refusals()])
def test_a_refused_declaration_leaves_its_scene_as_it_was(tmp_path, name, how) -> None:
    s = scene(tmp_path)
    s.image("gen/taken", "a still", model=IMAGE_MODEL)
    other = scene(tmp_path / "other")
    before = _state(s)
    with pytest.raises(Exception):
        how(s, other)
    assert _state(s) == before, name


FIRST = [r for r in _refusals() if "duplicate" not in r[0] and "image as reference video" not in r[0]]


@pytest.mark.parametrize("name, how", FIRST, ids=[r[0] for r in FIRST])
def test_a_refused_first_declaration_leaves_its_scene_as_it_was(tmp_path, monkeypatch, name, how) -> None:
    """A scene's first declaration, its store not selected and its lock directory not read:
    refused, the lock directory is still the author's to set and no store is selected."""
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "default-blobs"))
    s = Scene(fps=30)
    s.lock_dir = tmp_path / "scene.lock"
    other = scene(tmp_path / "other")
    before = _state(s)
    with pytest.raises(Exception):
        how(s, other)
    assert _state(s) == before, name
    assert not s._lock_read and s.selected_blob_store is None
    s.lock_dir = tmp_path / "elsewhere.lock"  # still the author's


@pytest.mark.parametrize("fails", ["the binding read", "the placeholder write"])
@pytest.mark.parametrize("verb", ["image", "video"])
def test_a_failing_binding_read_or_placeholder_write_leaves_the_scene_as_it_was(tmp_path, monkeypatch, fails,
                                                                               verb) -> None:
    import palladion.generation.generation as G
    import palladion_materializer.plates as plates

    def boom(*a, **k):
        raise OSError(f"{fails} failed")

    if fails == "the binding read":
        monkeypatch.setattr(G, "_status", boom)  # after the lock entry is read, as a hash that fails
    else:
        monkeypatch.setattr(plates, "plate", boom)
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "default-blobs"))
    s = Scene(fps=30)
    s.lock_dir = tmp_path / "scene.lock"
    before = _state(s)
    kw = {"model": IMAGE_MODEL} if verb == "image" else {"duration_s": 2}
    with pytest.raises(OSError, match=fails):
        getattr(s, verb)("gen/x", "p", **kw)
    assert _state(s) == before and not s._lock_read and s.selected_blob_store is None
    monkeypatch.undo()
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    assert getattr(s, verb)("gen/x", "p", **kw).request["id"] == "gen/x"  # the id is free again


@pytest.mark.parametrize("where, kw, fixed", [
    ("request.spec.prompt", {"prompt": "a \ud800 b"}, {"prompt": "a \u2603 b"}),
    ("request.spec.style", {"prompt": "p", "style": "\udfff"}, {"prompt": "p"}),
    ("request.id", {"asset_id": "gen/\ud800"}, {"asset_id": "gen/x"}),
])
def test_a_string_utf8_cannot_encode_is_refused_by_name_and_its_remedy_builds(tmp_path, where, kw, fixed) -> None:
    s = scene(tmp_path)
    args = {"asset_id": "gen/x", "prompt": "p", **kw}
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        s.image(args.pop("asset_id"), args.pop("prompt"), model=IMAGE_MODEL, **args)
    assert (e.value.code, Path(e.value.file).name, e.value.line) == ("MANIFEST_INVALID", "test_video_record.py", line)
    assert f"{where} holds an unpaired surrogate" in str(e.value) and not s._lock_read
    args = {"asset_id": "gen/x", "prompt": "p", **fixed}
    s.image(args.pop("asset_id"), args.pop("prompt"), model=IMAGE_MODEL, **args)  # the remedy
    vid = s.video("gen/v", "a \u2603 b", duration_s=2)
    s.timeline = vid
    package(s)


def test_a_negative_duration_is_c6s_refusal_naming_duration_s(tmp_path) -> None:
    s = scene(tmp_path)
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        s.video("gen/v", "p", duration_s=-2)
    assert (e.value.code, Path(e.value.file).name, e.value.line) == ("MANIFEST_INVALID", "test_video_record.py", line)
    assert "duration_s" in str(e.value)
    s.timeline = s.video("gen/v", "p", duration_s=2)  # the remedy
    package(s)


def test_a_video_added_a_second_time_is_reported_at_the_add(tmp_path) -> None:
    from palladion import runner

    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))
    s = scene(tmp_path)
    s.lock_dir = tmp_path / "probe.lock"
    vid = s.video("gen/clip", "push in", duration_s=2)
    first = here()
    s.timeline = Sequential(Wait(1), vid)
    second = here()
    s.timeline.add(vid)
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "probe.py") == runner.EXIT_ERROR
    d = json.loads((out / "report.json").read_text())["diagnostic"]
    assert d["code"] == "GENERATED_CLIP_PLACED_TWICE" and (Path(d["file"]).name, d["line"]) == (
        "test_video_record.py", second), d
    assert f"test_video_record.py:{first})" in d["message"], d


def test_a_refused_placement_leaves_its_scene_as_it_was(tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2)
    s.timeline = Sequential(vid, vid)
    before = _state(s)
    with pytest.raises(DiagnosticError):
        s.to_wire()
    assert _state(s) == before
