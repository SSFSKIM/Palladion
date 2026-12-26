"""What a package says of a figure against the plain form that it was recorded from."""
import numpy as np
import pytest

from palladion import expr as X
from palladion.figures import record, vrm
from palladion.figures.figure import Figure

from .test_figures import small


@pytest.fixture(scope="module")
def act(tmp_path_factory):
    d = tmp_path_factory.mktemp("figures")
    F = Figure(str(vrm.Source(small(d / "small.vrm")).write(d / "small")))
    return F.act({0: {"jawOpen": .1}, 1: {"jawOpen": .6, "head": {"turn": .4}}, 2: {"right hand": {"at": (-.2, -.3, 1.3)}}}, seconds=3)


def test_the_program_gives_what_the_plain_form_gives(act):
    F, t, K = act.figure, np.array([.0, .7, 1.4, 2.6]), act.figure.file.skins
    values = act.inputs(t)
    first = {k: float(np.asarray(v, float).ravel()[0]) for k, v in values.items()}
    R = record.Recording(F, first, lambda told: F.rig(F.said(told, 1), 1), list(K.meshes), ("head",))
    fields, ((name, count, waits),) = R.fields()
    told = [fields["inputs"][i] for i in waits]
    assert (name, count) == ("head", 13)
    assert any("head" in n for n in told) and not any("jawOpen" in n for n in told)  # a jaw moves no bone of the head's
    P = R.program
    out, S = P.run({repr(k): v for k, v in values.items() if repr(k) in P.inputs}, len(t)), act.state(t)
    for n, m in K.meshes.items():
        plain = K.palette(m, S)[:, :, :3].swapaxes(2, 3).reshape(len(t), -1)
        assert np.allclose(np.concatenate([out[n, "joint", j] for j in range(len(m.joints))], 1), plain, atol=1e-9)
        assert np.allclose(out[n, "numbers"], np.stack(K.key_values(m, S), 1), atol=1e-9)
    assert np.allclose(out["bone", "head"][:, :3], S.matrix("head")[:, :3, 3], atol=1e-9) and not R.leans


def test_what_leans_is_said_as_a_node_has_it():
    M = np.random.default_rng(5).normal(size=(40, 3, 3))
    R, s, k = record._upright(M)
    K = np.repeat(np.eye(3)[None], 40, 0)
    K[:, 0, 1], K[:, 0, 2], K[:, 1, 2] = k.T
    assert np.allclose(R @ K @ (np.eye(3) * s[:, None]), M) and np.allclose(np.linalg.det(R), 1)


def test_an_act_is_the_same_as_expressions(act):
    t = np.array([.0, .3, .95, 1.7, 2.9])
    plain, told = act.inputs(t), [act.inputs(X.lift(float(s))) for s in t]
    assert plain.keys() == told[0].keys()
    for k, v in plain.items():
        assert np.allclose([float(e[k]) for e in told], np.broadcast_to(v, t.shape), atol=1e-9), k


def test_a_skin_says_each_point_once(act):
    K = act.figure.file.skins
    s = record.skin(K, "face")
    (_, joints), = [x for x in s.stages if x[0] == "Joints"]
    begins, share = joints["Begins"], joints["Pulls"]["share"]
    assert np.allclose([share[a:b].sum() for a, b in zip(begins[:-1], begins[1:])], 1)
    assert s.mesh[0]["Indices"].max() < len(s.mesh[0]["Vertices"])
    assert len(record.skin_bytes(s)) and len(record.mesh_bytes(s.mesh[0]))
