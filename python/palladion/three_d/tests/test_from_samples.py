"""Meshes whose points are data over time (`Mesh.from_samples`)."""

import hashlib
import re
import warnings

import numpy as np
import pytest

import palladion as P
from palladion import core
from palladion.core import shapes
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError


@pytest.fixture(autouse=True)
def own_store(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    return tmp_path / "blobs"


def grid(n, m):
    a = np.arange(n * m).reshape(n, m)
    q = np.stack([a[:-1, :-1], a[1:, :-1], a[1:, 1:], a[:-1, 1:]], -1).reshape(-1, 4)
    return np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])


def waves(n=40, m=30, moments=5):
    x, y = np.meshgrid(np.linspace(0, 4, n), np.linspace(0, 3, m), indexing="ij")
    t = np.arange(moments)[:, None, None] / 24
    z = .2 * np.sin(2 * x + 3 * y + 5 * t)
    return np.stack([np.broadcast_to(x, z.shape), np.broadcast_to(y, z.shape), z], -1).reshape(moments, -1, 3), grid(n, m)


def read(root, sample):
    """A block's streams, in its own order, as shape_block.h says."""
    data = (root / "sha256" / sample.digest[:2] / sample.digest).read_bytes()
    assert hashlib.sha256(data).hexdigest() == sample.digest and len(data) == sample.size
    h = np.frombuffer(data, shapes.HEAD, 1)[0]
    n, k = int(h["points"]), int(h["values"])
    of = np.arange(n) // 64
    g = np.frombuffer(data, shapes.GROUPS, -(-n // 64), int(h["groups_at"])) if h["groups_at"] else None
    out = {}
    if h["places"] == 1:
        out["place"] = g["low"][of] + np.frombuffer(data, "<u2", 3 * n, int(h["places_at"])).reshape(-1, 3) * g["step"][of, None]
    else:
        out["place"] = np.frombuffer(data, "<f4", 3 * n, int(h["places_at"])).reshape(-1, 3)
    if h["speeds"] == 1:
        v = np.frombuffer(data, "<u4", n, int(h["speeds_at"])).astype(np.int64)
        away = np.stack([(v & 2047) - 1024, (v >> 11 & 2047) - 1024, 2 * ((v >> 22) - 512)], 1)
        out["velocity"] = g["middle"][of] + away * g["speed_step"][of, None]
    if h["normals"]:
        q = np.frombuffer(data, "<i2", 2 * n, int(h["normals_at"])).reshape(-1, 2) / 32767
        z = 1 - np.abs(q).sum(1)
        q = np.where(z[:, None] < 0, (1 - np.abs(q[:, ::-1])) * np.where(q >= 0, 1, -1), q)
        v = np.c_[q, z]
        out["normal"] = v / np.linalg.norm(v, axis=1, keepdims=True)
    if k:
        form = int(h["value_form"])
        v = np.frombuffer(data, "u1" if form == 1 else "<u2", n * k, int(h["values_at"])).reshape(-1, k)
        out["values"] = h["value_low"][:k] + v / (255 if form == 1 else 65535) * (h["value_high"][:k] - h["value_low"][:k])
    return out


def source_of(scene):
    got = container.read(scene.to_wire())
    package, resources = fb.ScenePackage.GetRootAs(got.ir), got.resources
    comp = package.Composition()
    surface = next(s for s in (comp.Nodes(k) for k in range(comp.NodesLength())) if s.KindType() == fb.NodeKind.Surface)
    f = fb.Surface()
    f.Init(surface.Kind().Bytes, surface.Kind().Pos)
    assert f.SourceType() == fb.SurfaceSource.SampledMesh
    s = fb.SampledMesh()
    s.Init(f.Source().Bytes, f.Source().Pos)
    return package, resources, f, s


def test_a_moment_is_what_was_given(own_store):
    points, faces = waves()
    foam = (points[..., 2] * 100 + 128).astype(np.uint8)
    speed = np.gradient(points, 1 / 24, axis=0)
    sea = P.Mesh.from_samples(24, dict(place=points, velocity=speed, foam=foam), faces, color_by="foam", palette=[P.BLUE, P.WHITE])
    shape = sea.node.shape
    c = shape.constant
    assert sorted(c.numbers) == list(range(len(points[0]))) and shape.carried and shape.step == 705_600_000 // 24
    for k, s in enumerate(shape.samples):
        got = read(own_store, s)
        assert np.abs(got["place"] - points[k][c.numbers]).max() < 2e-5 and s.error == pytest.approx(np.linalg.norm(got["place"] - points[k][c.numbers], axis=1).max(), rel=.02)
        assert np.abs(got["velocity"] - speed[k][c.numbers]).max() < 2e-3
        assert (got["values"][:, 0] == foam[k][c.numbers]).all()
    # the same triangles, turned and in another order
    own = {tuple(np.roll(t, -int(t.argmin()))) for t in faces}
    assert {tuple(np.roll(t, -int(t.argmin()))) for t in c.numbers[c.vertices[c.indices]]} == own
    assert np.median(np.ptp(points[0][c.numbers][: len(c.numbers) // 64 * 64].reshape(-1, 64, 3), axis=1).max(1)) < 1.3  # a group lies together
    assert sea.rounding < 2e-5 and 3.9 < sea.width <= 4.01


def test_speeds_are_made_where_there_are_none(own_store):
    points, faces = waves()
    sea = P.Mesh.from_samples(24, iter(points), faces)
    n = sea.node.shape.constant.numbers
    speeds = [read(own_store, s)["velocity"] for s in sea.node.shape.samples]
    assert np.abs(speeds[2] - (points[3] - points[1])[n] * 12).max() < 2e-3
    assert np.abs(speeds[0] - (points[1] - points[0])[n] * 24).max() < 2e-3
    assert (sea.node.shape.samples[1].digest == P.Mesh.from_samples(24, points, faces).node.shape.samples[1].digest)


def test_the_package_names_each_moment(own_store):
    points, faces = waves()

    def build(**kw):
        scene = P.Scene()
        scene.add(P.Mesh.from_samples(24, dict(place=points, foam=points[..., 2]), faces, **kw))
        return source_of(scene)

    package, resources, surface, s = build(sliding=True, color_by="foam", palette=[P.BLUE, P.WHITE])
    assert s.SamplesLength() == 5 and s.SampleStep() == 705_600_000 // 24 and s.Between() == fb.ShapeBetween.Mixed and s.Values(0) == b"foam"
    assert surface.ColorBy().Value() == fb.SurfaceValue.Vertex and surface.ColorBy().Of() == 0 and not surface.ColorBy().Automatic()
    for k in range(5):
        blob = package.Blobs(s.Samples(k).Points())
        assert blob.Role() == b"shape"
        assert (own_store / "sha256" / bytes(blob.Digest().Bytes(j) for j in range(32)).hex()[:2]).is_dir()
    m = fb.ShapeMesh.GetRootAs(resources[s.Mesh().Index()][1])
    assert m.Points() == 1200 and m.IndicesLength() == 3 * len(faces) and m.VerticesIsNone() and m.SharesIsNone() and m.NumbersLength() == 1200


def test_a_font_beside_it_moves_no_blob(monkeypatch):
    from palladion import files
    from palladion.core import nodes

    points, faces = waves()
    scene = core.Scene(24)
    scene.add(P.Mesh.from_samples(24, points, faces).node)
    monkeypatch.setattr(files, "size", lambda digest: 7)
    for first in "0f":  # before all of them, or after
        scene.add(nodes.Text("sea", style=nodes.TextStyle(font_family="sha256:" + first * 64)))
        package, _, _, s = source_of(scene)
        assert package.BlobsLength() == 6 + (first == "f")
        assert all(package.Blobs(s.Samples(k).Points()).Role() == b"shape" for k in range(5))


def test_each_group_is_a_small_box():
    at = np.random.default_rng(3).random((64 * 37 + 5, 3))
    order = shapes.near_order(at, 64)
    assert sorted(order) == list(range(len(at)))
    boxes = [np.ptp(at[order[k:k + 64]], axis=0) for k in range(0, len(at), 64)]
    assert max(b.max() for b in boxes) < .6 and np.mean([b.prod() for b in boxes]) < 2 / 37


def cube():
    p = np.array([[x, y, z] for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
    f = [[0, 1, 3], [0, 3, 2], [4, 6, 7], [4, 7, 5], [0, 4, 5], [0, 5, 1], [2, 3, 7], [2, 7, 6], [0, 2, 6], [0, 6, 4], [1, 5, 7], [1, 7, 3]]
    return p, np.array(f)


def test_a_crease_gives_a_point_a_vertex_for_each_side():
    p, f = cube()
    c = shapes.constant(p, f, normals="smooth", crease=.5, uvs=None, colors=None)
    assert len(c.vertices) == 24 and (np.bincount(c.vertices) == 3).all() and c.shares is None
    c = shapes.constant(p, f, normals="smooth", crease=None, uvs=None, colors=None)
    assert len(c.vertices) == 8 and c.shares is None
    c = shapes.constant(p, f, normals="flat", crease=None, uvs=None, colors=None)
    assert len(c.vertices) == 36


def test_a_seam_shares_its_normal():
    p, f = cube()
    uvs = np.random.default_rng(0).random((12, 3, 2))
    c = shapes.constant(p, f, normals="smooth", crease=None, uvs=uvs, colors=None)
    assert len(c.vertices) == 36 and len(np.unique(c.shares)) == 8
    assert all(len(np.unique(c.vertices[c.shares == s])) == 1 for s in np.unique(c.shares))
    corners = {tuple(np.float32(np.r_[p[f[t, k]], uvs[t, k]])) for t in range(12) for k in range(3)}
    assert {tuple(np.float32(np.r_[p[c.numbers[c.vertices[v]]], c.uvs[v]])) for v in c.indices.reshape(-1)} == corners


def test_a_normal_given_is_kept(own_store):
    points, faces = waves()
    n = np.random.default_rng(1).normal(size=points.shape)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    sea = P.Mesh.from_samples(24, dict(place=points, normal=n), faces)
    got = read(own_store, sea.node.shape.samples[3])["normal"]
    assert np.abs(got - n[3][sea.node.shape.constant.numbers]).max() < 2e-4


def test_threads_far_apart_are_kept_as_floats(own_store):
    at = np.random.default_rng(2).random((400, 1, 3)) * 1000 + np.array([[0, 0, 0], [1e-4, 0, 0], [0, 1e-4, 0]])
    p = at.reshape(-1, 3)
    m = P.Mesh.from_samples(24, p[None], np.arange(1200).reshape(-1, 3))
    data = (own_store / "sha256" / m.node.shape.samples[0].digest[:2] / m.node.shape.samples[0].digest).read_bytes()
    assert np.frombuffer(data, shapes.HEAD, 1)[0]["places"] == 2


@pytest.mark.parametrize("change, says", [
    (lambda p: dict(place=np.where(np.arange(p.size).reshape(p.shape) == 3 * 1200 * 2 + 7, np.nan, p)), "moment 2, point 2"),
    (lambda p: dict(place=p, a=p[..., 0], b=p[..., 0], c=p[..., 0], d=p[..., 0], e=p[..., 0]), "5 values"),
    (lambda p: dict(foam=p[..., 0]), "says no place"),
    (lambda p: dict(place=p, velocity=p[:3]), "disagree"),
    (lambda p: iter([p[0], p[1][:50]]), "moment 1 has 50 points"),
    (lambda p: [], "no moment"),
    (lambda p: dict(place=p, height=p[..., 0]), "named height"),
])
def test_what_is_wrong_is_named(change, says):
    points, faces = waves()
    with pytest.raises(DiagnosticError, match=says):
        P.Mesh.from_samples(24, change(points), faces)


def test_a_palettes_own_values_are_its_range():
    points, faces = waves()
    foam = np.ones(points.shape[:2])
    for more in ({}, {"color_by": "foam"}):
        sea = P.Mesh.from_samples(24, dict(place=points, foam=foam), faces, palette=[(P.BLUE, -2), (P.GREEN, 0), (P.RED, 3)], **more)
        assert sea.node.color_by.range == (-2, 3)
    plain = P.Mesh.from_samples(24, points, faces)
    plain.color_by = "height"
    assert plain.node.color_by.range == pytest.approx((-.2, .2), abs=.01)


def ball(n):
    """A closed ball of so many rings."""
    u, v = np.linspace(0, np.pi, n), np.linspace(0, 2 * np.pi, 2 * n)
    x = np.stack([np.sin(u)[:, None] * np.cos(v), np.sin(u)[:, None] * np.sin(v), np.repeat(np.cos(u)[:, None], 2 * n, 1)], -1)
    return x.reshape(-1, 3), grid(n, 2 * n)


def own_faces(root, sample):
    digest, size, points, triangles = sample.faces
    data = (root / "sha256" / digest[:2] / digest).read_bytes()
    assert hashlib.sha256(data).hexdigest() == digest and len(data) == size
    m = fb.ShapeMesh.GetRootAs(data)
    assert m.Bare() and m.Points() == points and m.IndicesLength() == 3 * triangles and m.VerticesIsNone()
    return m.IndicesAsNumpy().reshape(-1, 3)


def test_a_flip_book_has_faces_of_its_own_at_each_moment(own_store):
    moments = [ball(12), ball(20)]
    heat = [np.arange(len(p)) / len(p) for p, _ in moments]
    book = P.Mesh.flip_book(24, ((dict(place=p, velocity=-p, heat=h), f) for (p, f), h in zip(moments, heat, strict=True)), color_by="heat", palette=[P.BLUE, P.RED])
    shape = book.node.shape
    assert shape.constant is None and not shape.carried and shape.step == 705_600_000 // 24 and len(shape.samples) == 2
    for s, (p, f) in zip(shape.samples, moments, strict=True):
        got, tri = read(own_store, s), own_faces(own_store, s)
        assert len(got["place"]) == len(p) and len(tri) == len(f)
        middle = lambda x: x.astype(np.float64).mean(1)  # noqa: E731
        apart = np.linalg.norm(middle(got["place"][tri])[:, None] - middle(p[f])[None], axis=2)
        assert apart.min(1).max() < 1e-3 and len(set(apart.argmin(1))) == len(f)  # each triangle is there once
        assert np.abs(got["velocity"] + got["place"]).max() < 4e-3
        away = np.linalg.norm(got["place"], axis=1)
        assert (np.abs((got["normal"] * got["place"]).sum(1)) > .97 * away).all()  # it is round
        assert s.fastest == pytest.approx((1, 1, 1), abs=.03)
    flat = P.Mesh.flip_book(24, moments, normals="flat").node.shape.samples[0]
    assert flat.faces[2] == 3 * flat.faces[3] == 3 * len(moments[0][1]) and flat.fastest == (0, 0, 0)


def test_the_package_names_the_faces_of_each_moment(own_store):
    scene = P.Scene()
    scene.add(P.Mesh.flip_book(12, [ball(6), (np.zeros((0, 3)), np.zeros((0, 3), int)), ball(9)]))
    package, resources, surface, s = source_of(scene)
    assert s.Mesh() is None and s.SamplesLength() == 3 and not resources
    for k, points in enumerate((72, 3, 162)):
        m = s.Samples(k)
        assert m.Count() == points and package.Blobs(m.Mesh()).Role() == b"faces" and package.Blobs(m.Points()).Role() == b"shape"


def test_a_moment_at_which_there_is_nothing_says_nothing(own_store):
    p, f = ball(12)
    heat = np.linspace(300, 305, len(p))
    book = P.Mesh.flip_book(24, [(dict(place=p, heat=heat), []), (dict(place=p + 9, heat=heat), f)], color_by="heat", crease=.5)
    assert [s.nothing for s in book.node.shape.samples] == [True, False] and book.node.color_by.range == pytest.approx((300, 305))
    high = P.Mesh.flip_book(24, [(p, []), (p + 9, f)], color_by="height")
    assert high.node.color_by.range[0] > 7
    P.Mesh.flip_book(24, [(p, [])], color_by="height")


def test_a_flip_book_says_what_is_wrong(own_store):
    points, faces = waves()
    with pytest.raises(DiagnosticError, match="flip_book"):
        P.Mesh.from_samples(24, [(points[0], faces), (points[1], faces)], None)
    with pytest.raises(DiagnosticError, match="moment 1 is no pair"):
        P.Mesh.flip_book(24, [(points[0], faces), points[1]])
    with pytest.raises(DiagnosticError, match="moment 1 says place and no values, and the first place, velocity"):
        P.Mesh.flip_book(24, [(dict(place=points[0], velocity=points[0]), faces), (points[1], faces)])
    with pytest.raises(DiagnosticError, match="there is no moment"):
        P.Mesh.flip_book(24, [])


@pytest.mark.parametrize("change, says", [
    (lambda v: v, None),
    (lambda v: v / 24, "0.04[0-9]* times as long"),
    (lambda v: v[..., [2, 1, 0]], "another way"),
])
def test_speeds_that_do_not_fit_the_points_are_said(own_store, change, says):
    points, faces = waves()
    points[0] = points[1] - 1e-9  # it begins at rest
    speed = change(np.gradient(points, 1 / 24, axis=0))
    from palladion.three_d.mesh import SpeedWarning
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        P.Mesh.from_samples(24, dict(place=points, velocity=speed), faces)
        P.Mesh.from_samples(24, dict(place=points, velocity=3 * speed), faces, sliding=True)
    got = [str(w.message) for w in got if issubclass(w.category, SpeedWarning)]
    assert len(got) == (says is not None) and all(re.search(says, g) and "sliding=True" in g for g in got), got


def test_a_build_finds_the_samples_where_the_script_put_them(own_store, tmp_path):
    from palladion import runner
    from palladion.client.client import default_daemon
    if not default_daemon().is_file():
        pytest.skip("no palladiond is built")
    points, faces = waves()
    scene = P.Scene()
    scene.add(P.Mesh.from_samples(24, points, faces))
    scene.wait(.2)
    script = tmp_path / "scene.py"
    script.write_text("")
    assert runner.run(scene, ["--build", "--out", str(tmp_path / "out")], script=script) == runner.EXIT_OK, (tmp_path / "out/report.json").read_text()


def test_a_generator_may_go_on_in_its_own_arrays(own_store):
    points, faces = waves()

    def moments():
        foam = np.zeros(len(points[0]))
        for p in points:
            foam += 1
            yield dict(place=p, foam=foam)

    sea = P.Mesh.from_samples(24, moments(), faces, color_by="foam")
    assert [s.values for s in sea.node.shape.samples] == [((float(k), float(k)),) for k in range(1, 6)]


def test_no_speed_is_made_up_for_a_grid_that_the_thing_slides_through(own_store):
    points, faces = waves()
    sea = P.Mesh.from_samples(24, points, faces, sliding=True)
    assert "velocity" not in read(own_store, sea.node.shape.samples[1])


def test_the_record_says_how_fast_the_points_go(own_store):
    points, faces = waves()
    v = np.gradient(points, 1 / 24, axis=0)
    sea = P.Mesh.from_samples(24, dict(place=points, velocity=v), faces)
    for s, own in zip(sea.node.shape.samples, v, strict=True):
        kept = np.abs(read(own_store, s)["velocity"]).max(0)
        assert (kept <= np.array(s.fastest) + 1e-9).all() and s.fastest == pytest.approx(np.abs(own).max(0), rel=.01, abs=1e-6)


def test_its_colour_goes_over_to_another_of_its_values(own_store):
    points, faces = waves()
    n = points.shape[:2]
    sea = P.Mesh.from_samples(24, dict(place=points, foam=np.ones(n) * np.linspace(0, 1, n[1]), heat=np.ones(n) * np.linspace(5, 9, n[1])), faces, color_by="foam")
    sea.color_by = "heat"
    assert sea.node.shape_value == "heat" and sea.node.color_by.range == (5, 9)
    sea.color_by = "height"
    assert sea.color_by == "height" and sea.node.color_by.range == pytest.approx((-.2, .2), abs=.01)
    stated = P.Mesh.from_samples(24, dict(place=points, heat=np.ones(n)), faces, color_by="height", color_range=(-5, 5))
    stated.color_by = "heat"
    assert stated.node.color_by.range == (-5, 5)
    with pytest.raises(DiagnosticError, match="'foam', 'heat'"):
        sea.color_by = "speed"


@pytest.mark.parametrize("how", ["scene", "flag", "scene within"])
def test_a_build_finds_them_in_the_store_it_was_told(own_store, tmp_path, how):
    from palladion import runner
    from palladion.client.client import default_daemon
    from palladion_materializer.blobstore import BlobStore
    if not default_daemon().is_file():
        pytest.skip("no palladiond is built")
    points, faces = waves()
    other, made = tmp_path / "other", []

    class Sea(P.Scene):
        def construct(self):
            self.blob_store = BlobStore(other)
            made.append(P.Mesh.from_samples(24, points, faces))
            self.add(*made)
            self.wait(.2)

    scene = Sea() if how == "scene within" else P.Scene()
    if how != "scene within":
        made.append(P.Mesh.from_samples(24, points, faces))
        scene.add(*made)
        scene.wait(.2)
    if how == "scene":
        scene.blob_store = BlobStore(other)
    (script := tmp_path / "scene.py").write_text("")
    more = ["--blob-root", str(other)] if how == "flag" else []
    assert runner.run(scene, ["--build", "--out", str(tmp_path / "out"), *more], script=script) == runner.EXIT_OK, (tmp_path / "out/report.json").read_text()
    there = {f.name for f in (other / "sha256").rglob("*") if f.is_file()}
    assert {s.digest for s in made[0].node.shape.samples} <= there


def test_only_a_package_hands_over_the_samples_that_it_names(own_store, tmp_path):
    from types import SimpleNamespace

    from palladion import files
    from palladion.client.client import Roots
    points, faces = waves()
    scene = P.Scene()
    scene.add(sea := P.Mesh.from_samples(24, points, faces))
    P.Mesh.from_samples(24, points + 1, faces)
    client = SimpleNamespace(roots=Roots(blobs=tmp_path / "other"))
    files.hand(client, b"some text to measure")
    assert not (tmp_path / "other").exists()
    files.hand(client, scene.to_wire(), package=True)
    assert {f.name for f in (tmp_path / "other/sha256").rglob("*") if f.is_file()} == {s.digest for s in sea.node.shape.samples}


def test_how_much_of_an_image_a_square_metre_shows(own_store):
    points, faces = waves(moments=1)
    points[..., 2] = 0  # three metres by four
    uvs = points[0, :, :2] / (2, 1)
    assert shapes.constant(points[0], faces, normals="smooth", crease=None, uvs=uvs, colors=None).uv_area == pytest.approx(.5)


def test_a_material_reads_the_named_number_at_every_moment(own_store):
    from palladion.shader.tests.test_materials import marble

    points, faces = waves()
    data = dict(place=points, foam=np.zeros(points.shape[:2]), heat=points[..., 2] + 5)
    sea = P.Mesh.from_samples(24, data, faces, material=marble(), values="heat")
    shape = sea.node.shape
    assert shape.names == ("heat", "foam")
    for k, sample in enumerate(shape.samples):
        numbers = read(own_store, sample)["values"]
        np.testing.assert_allclose(numbers[:, 0], data["heat"][k, shape.constant.numbers], atol=.002)
        assert not numbers[:, 1].any()
    with pytest.raises(DiagnosticError, match="salt.*foam.*heat"):
        P.Mesh.from_samples(24, data, faces, material=marble(), values="salt")
