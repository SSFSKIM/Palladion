"""A small VRM made here (bones, a face of nine points, two keys), read, drafted a card, and told to do things."""
import copy
import json
import math
import shutil
import struct
import tomllib
import zlib

import numpy as np
import pytest

import palladion as P
from palladion.core import lighting
from palladion.figures import limbs, vrm
from palladion.figures.card import Card
from palladion.figures.figure import Figure
from palladion.figures.divide import Division
from palladion.rig import people

#: Where each bone stands from its parent, y up and facing z, as VRM 1 has it.
BONES = {"hips": (None, (0, 1, 0)), "spine": ("hips", (0, .1, 0)), "chest": ("spine", (0, .2, 0)), "neck": ("chest", (0, .2, 0)), "head": ("neck", (0, .08, 0))}
for s, x in (("left", 1), ("right", -1)):
    BONES |= {f"{s}Shoulder": ("chest", (.04 * x, .15, 0)), f"{s}UpperArm": (f"{s}Shoulder", (.12 * x, 0, 0)), f"{s}LowerArm": (f"{s}UpperArm", (.27 * x, 0, 0)), f"{s}Hand": (f"{s}LowerArm", (.24 * x, 0, 0)),
              f"{s}UpperLeg": ("hips", (.09 * x, -.05, 0)), f"{s}LowerLeg": (f"{s}UpperLeg", (0, -.44, .005)), f"{s}Foot": (f"{s}LowerLeg", (0, -.42, -.005))}
    for f, z in (("Index", .02), ("Middle", 0), ("Ring", -.02), ("Little", -.04)):
        BONES |= {f"{s}{f}Proximal": (f"{s}Hand", (.08 * x, 0, z)), f"{s}{f}Intermediate": (f"{s}{f}Proximal", (.035 * x, 0, 0)), f"{s}{f}Distal": (f"{s}{f}Intermediate", (.025 * x, 0, 0))}
FACE = np.array([(x, y, .1) for y in (1.6, 1.7, 1.75) for x in (-.05, 0, .05)], np.float32)


def small(path):
    names, body, views, accessors = list(BONES), b"", [], []

    def put(a, kind, **more):
        nonlocal body
        a = np.ascontiguousarray(a)
        views.append(dict(buffer=0, byteOffset=len(body), byteLength=a.nbytes))
        accessors.append(dict(bufferView=len(views) - 1, componentType={"f": 5126, "H": 5123}[a.dtype.char], count=len(a), type=kind, **more))
        body += a.tobytes() + b"\0" * (-a.nbytes % 4)
        return len(accessors) - 1

    where = {}
    for n, (up, by) in BONES.items():
        where[n] = np.array(by, float) + (where[up] if up else 0)
    back = np.repeat(np.eye(4, dtype=np.float32)[None], len(names), 0)
    back[:, :3, 3] = [-where[n] for n in names]
    tris = np.array([(a, a + 1, a + 4, a, a + 4, a + 3) for a in (0, 1, 3, 4)], np.uint16).ravel()
    keys = {"jaw": np.where(FACE[:, 1:2] < 1.65, (0, -.02, 0), 0), "lid_L": np.where(FACE[:, :1] > .01, (0, -.01, 0), 0), "lid_R": np.where(FACE[:, :1] < -.01, (0, -.01, 0), 0)}
    prim = dict(attributes=dict(POSITION=put(FACE, "VEC3"), JOINTS_0=put(np.tile(np.array([names.index("head"), 0, 0, 0], np.uint16), (9, 1)), "VEC4"), WEIGHTS_0=put(np.tile(np.array([1, 0, 0, 0], np.float32), (9, 1)), "VEC4")),
                indices=put(tris, "SCALAR"), targets=[dict(POSITION=put(k.astype(np.float32), "VEC3")) for k in keys.values()], material=0)
    nodes = [dict(name="b" + n, translation=[float(v) for v in BONES[n][1]], children=[i for i, m in enumerate(names) if BONES[m][0] == n]) for n in names] + [dict(mesh=0, skin=0)]
    bind = lambda i: dict(morphTargetBinds=[dict(node=len(names), index=i, weight=1)])  # noqa: E731
    g = dict(asset=dict(version="2.0"), nodes=nodes, meshes=[dict(name="face", primitives=[prim])], skins=[dict(joints=list(range(len(names))), inverseBindMatrices=put(back.transpose(0, 2, 1).reshape(-1, 16), "MAT4"))],
             materials=[dict(name="skin", pbrMetallicRoughness=dict(baseColorFactor=[.8, .6, .5, 1]))], accessors=accessors, bufferViews=views, buffers=[dict(byteLength=len(body))],
             extensions=dict(VRMC_vrm=dict(meta=dict(name="Small", authors=["us"]), humanoid=dict(humanBones={n: dict(node=i) for i, n in enumerate(names)}), expressions=dict(preset=dict(aa=bind(0), blinkLeft=bind(1), blinkRight=bind(2))))))
    text = json.dumps(g).encode()
    text += b" " * (-len(text) % 4)
    path.write_bytes(b"glTF" + struct.pack("<II", 2, 28 + len(text) + len(body)) + struct.pack("<I", len(text)) + b"JSON" + text + struct.pack("<I", len(body)) + b"BIN\0" + body)
    return path


@pytest.fixture(scope="module")
def figure(tmp_path_factory):
    d = tmp_path_factory.mktemp("figures")
    return Figure(str(vrm.Source(small(d / "small.vrm")).write(d / "small")))


def with_pictures(path, material: dict, *pictures):
    """The small one's file with pictures in it, h x w x 3, that its material names by their number."""
    b = path.read_bytes()
    n = struct.unpack("<I", b[12:16])[0]
    g, body = json.loads(b[20:20 + n]), b[28 + n:]
    g["materials"][0] |= material
    g["images"], g["textures"] = [], []
    for a in pictures:
        rows = b"".join(b"\0" + r.tobytes() for r in a.astype(np.uint8))
        chunk = lambda kind, d: struct.pack(">I", len(d)) + kind + d + struct.pack(">I", zlib.crc32(kind + d))  # noqa: E731
        png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", a.shape[1], a.shape[0], 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")
        g["bufferViews"].append(dict(buffer=0, byteOffset=len(body), byteLength=len(png)))
        g["textures"].append(dict(source=len(g["images"])))
        g["images"].append(dict(bufferView=len(g["bufferViews"]) - 1, mimeType="image/png"))
        body += png + b"\0" * (-len(png) % 4)
    g["buffers"][0]["byteLength"] = len(body)
    text = json.dumps(g).encode()
    text += b" " * (-len(text) % 4)
    path.write_bytes(b"glTF" + struct.pack("<II", 2, 28 + len(text) + len(body)) + struct.pack("<I", len(text)) + b"JSON" + text + struct.pack("<I", len(body)) + b"BIN\0" + body)
    return path


@pytest.mark.skipif(shutil.which("ffmpeg") is None, reason="a texture is read by ffmpeg")
def test_a_skin_has_the_relief_and_the_shine_of_its_file(tmp_path):
    y, x = np.mgrid[:32, :32]
    shine, relief = np.stack([0 * x, 100 + 4 * x, 255 * (x > 15)], 2), np.stack([128 + 0 * x, 200 + 0 * x, 230 + 0 * x], 2)
    material = dict(pbrMetallicRoughness=dict(baseColorFactor=[.8, .6, .5, 1], roughnessFactor=.5, metallicRoughnessTexture=dict(index=0)), normalTexture=dict(index=1))
    F = Figure(str(vrm.Source(with_pictures(small(tmp_path / "small.vrm"), material, shine, relief)).write(tmp_path / "small")))
    look = F.file.looks["face"]
    assert np.allclose(F.file.pictures[look["rough"]], shine[..., 1] / 2, atol=1.5) and set(np.unique(F.file.pictures[look["metal"]])) == {0, 255} and tuple(F.file.pictures[look["normal"]][3, 3]) == (128, 200, 230)  # as `P.Model` has it
    s = P.Scene()
    s.add(who := P.Figure(str(tmp_path / "small"), alive=0))
    assert {m.kind for m in next(n for n in lighting.preorder(who.node) if getattr(n[0], "maps", ()))[0].maps} == {"metal_rough", "normal"}
    other = material | dict(normalTexture=dict(index=1, extensions=dict(KHR_texture_transform=dict(scale=[4, 4]))))
    assert "normal" not in Figure(str(vrm.Source(with_pictures(small(tmp_path / "small.vrm"), other, shine, relief)).write(tmp_path / "other"))).file.looks["face"]


def test_it_stands_as_the_file_has_it_and_faces_us(figure):
    P = figure.file.skins.points("face", figure.rig({}, 1), "skin")[0]
    assert np.allclose(sorted(map(tuple, P.round(6))), sorted((round(float(x), 6), round(float(-z), 6), round(float(y), 6)) for x, y, z in FACE), atol=1e-6)


def test_the_draft_knows_the_face_by_what_the_file_calls_its_shapes(figure):
    assert figure.card.face["jawOpen"] == [("keys|prop:aa", None, 1.0)]
    assert figure.card.face["eyeBlinkLeft"] == [("keys|prop:blinkLeft", None, 1.0)]
    rest, open_ = (figure.file.skins.points("face", figure.state(p), "skin")[0] for p in ({}, {"jawOpen": .5}))
    assert np.isclose((rest - open_)[:, 2].max(), .01, atol=1e-4)
    with pytest.warns(UserWarning, match="no 'noseSneer'"):
        figure.pose({"noseSneer": 1})


def test_a_foot_stands_until_it_is_put_elsewhere(figure):
    act = figure.act({1: {"left foot": {"at": (.3, -.2, .1)}, "hips": {"shift": (0, 0, -.1)}}, 2: {"left foot": {"at": (.3, .1, .1)}}}, alive=0)
    foot = act.state([0, .4, 1.2, 2.2]).matrix(figure.card.side(figure.card.body["foot"], "left"))[:, :3, 3]
    assert np.allclose(foot[:2], figure.rig.bones[figure.card.side(figure.card.body["foot"], "left")]["rest"][:3, 3], atol=1e-6)
    high = figure.rig.bones[figure.card.side(figure.card.body["foot"], "left")]["rest"][2, 3]
    assert np.allclose(foot[2:], [(.3, -.2, .1 + high), (.3, .1, .1 + high)], atol=1e-6)  # it is its sole that is put there


def test_a_pose_on_the_other_side(figure):
    a = figure.pose({"right hand": {"at": "right side", "by": (.1, 0, .2), "fingers": (.6, .8, 0)}, "head": {"turn": .3, "nod": .1, "tilt": .2}, "mouthSmileLeft": .5, "left elbow": "out"})
    b = figure.pose({"left hand": {"at": "left side", "by": (-.1, 0, .2), "fingers": (-.6, .8, 0)}, "head": {"turn": -.3, "nod": .1, "tilt": -.2}, "mouthSmileRight": .5, "right elbow": "out"})
    assert dict(a.mirrored()) == dict(b) and a.mirrored().mirrored() == a


@pytest.mark.parametrize("at", [(.1, -.35, 1.3), (-.2, -.2, 1.7), (.3, .1, .9)])
def test_a_hand_is_where_it_is_put_and_its_arm_keeps_its_lengths(figure, at):
    S = figure.state({"right hand": {"at": at, "with": "wrist"}, "chest": {"turn": .2}})
    a, b, c = (S.matrix(f"right{n}")[0, :3, 3] for n in ("UpperArm", "LowerArm", "Hand"))
    assert np.isclose(np.linalg.norm(b - a), .27) and np.isclose(np.linalg.norm(c - b), .24)
    far = np.linalg.norm(np.array(at) - a)
    assert np.allclose(c, at, atol=1e-6) or far > .509 and np.allclose((c - a) / np.linalg.norm(c - a), (np.array(at) - a) / far, atol=1e-6)


def test_feet_stay_where_they_stand(figure):
    a, b = (figure.state(p).matrix("leftFoot")[0] for p in ({}, {"hips": {"shift": (.05, .02, -.15), "nod": -.2}}))
    assert np.allclose(a, b, atol=1e-5)


def test_a_change_waits_and_is_there_at_its_moment(figure):
    act = figure.act({0: {}, 3: {"jawOpen": 1}, (4, 6): {"jawOpen": 0}}, within=.4, alive=0)
    jaw = act.said([0, 2.55, 3, 4, 5, 6])["keys|prop:aa"]
    assert np.allclose(jaw[[0, 1, 2, 3, 5]], [0, 0, 1, 1, 0], atol=1e-6) and .2 < jaw[4] < .8


def test_a_word_of_the_face_may_take_its_own_time(figure):
    act = figure.act({3: {"jawOpen": 1, "eyeBlinkLeft": 1}}, within={"jawOpen": 1.5}, overlap={"eyeBlink": .2}, alive=0)
    said = act.said([1.4, 1.8, 2.8, 2.95, 3.2])
    jaw, lid = said["keys|prop:aa"], said["keys|prop:blinkLeft"]
    assert jaw[0] == 0 < jaw[1] < jaw[2] < 1 and np.allclose(lid[[0, 1, 2]], 0, atol=1e-6) and 0 < lid[3] < 1 and np.isclose(lid[4], 1)


def test_eyes_go_before_the_head(figure):
    act = figure.act({0: {"gaze": (0, -3, 1.6)}, 2: {"gaze": {"at": (2, -2, 1.6), "head": .8}}}, alive=0)
    S = act.state([0, 1.95, 2.1, 3.5])
    turn = np.arctan2(S.matrix("head")[:, 1, 0], S.matrix("head")[:, 0, 0])
    assert abs(turn[1]) < .1 * turn[3] and .5 < turn[3] < .85
    assert act.gaze.timed[1].eyes(np.array([2.1]))[0] > .8 > act.gaze.timed[1].heads(np.array([2.1]))[0]


def test_the_eyes_go_alone_where_the_head_is_to_be_still(figure):
    act = figure.act({0: {"gaze": {"at": (2, -2, 1.6), "head": .8}}, 2: {"gaze": {"at": (.5, -1, 1), "head": "still"}}}, alive=0)
    S, eyes = act.state([1, 3]).matrix("head"), act.gaze.values(np.array([1., 3.]))
    assert np.allclose(S[0], S[1], atol=1e-6)
    assert [v.round(6).tolist() for k, v in eyes.items() if k[1][0] == "eyes"] == [[1, 0], [0, 1]]
    with pytest.raises(ValueError, match="'still', where it stays"):
        figure.pose({"gaze": {"at": (0, -1, 1), "head": "yes"}})


def test_blinks_of_ones_own_only(figure):
    assert figure.act({0: {}}, seconds=30, blinks=(4.5,), blinking=0).blinks == [4.5] and len(figure.act({0: {}}, seconds=30, blinks=(4.5,)).blinks) > 4


def test_eyes_wide_with_surprise_stay_open(figure):
    act = figure.act({0: {"eyes": {"wide": 1}}}, seconds=30)
    inside = np.linspace(1, 29, 2000)
    lids = lambda a: a.inputs(inside)["face", ("number", "blink")].max()  # noqa: E731
    assert act.blinks and lids(act) < 1e-9 < .9 < lids(figure.act({0: {}}, seconds=30))
    assert lids(figure.act({0: {"eyes": {"wide": 1}}}, seconds=30, blinks=(4.5,))) > .9  # one that is asked for comes


def test_a_start_goes_through_the_body_before_the_eyes_know_where_to_look(figure):
    """Lids first, then head and shoulders, then the trunk, whose knees give, and it passes by itself."""
    starts, stands = (figure.act({0: {}, **p}, alive=0, seconds=4) for p in ({1.0: {"startled": 1}, 1.4: {"gaze": (2, -1, 1.6)}}, {1.4: {"gaze": (2, -1, 1.6)}}))
    t = np.linspace(0, 4, 401)
    by = lambda bone: np.linalg.norm(starts.state(t).matrix(bone)[:, :3, 3] - stands.state(t).matrix(bone)[:, :3, 3], axis=1)  # noqa: E731
    head, hips, hand = by("head"), by("hips"), by("rightHand")
    first = [t[np.argmax(x > .15 * x.max())] for x in (starts.inputs(t)["face", ("number", "blink")], head, hips)]
    assert 1.0 < first[0] < first[1] < first[2] < 1.2 and head.max() > .03 and .02 < hips.max() < .06 and hand.max() > .05
    assert max(x[t < 1.0].max() for x in (head, hips, hand)) < 1e-9 and max(x[-50:].max() for x in (head, hips, hand)) < 1e-3
    lids = starts.inputs(t)["gaze", "down"]
    assert lids.max() < 1e-9  # and doesn't blink a second time as it looks


def test_a_body_goes_after_a_hand_and_sits_where_it_is_put(figure):
    chest = lambda p: figure.state(p).matrix("chest")[0, :3, :3]  # noqa: E731
    near, far = ({"right hand": {"at": at, "with": "wrist"}} for at in ((-.2, -.2, 1.25), (-.2, -.52, 1.45)))
    turn = lambda R: np.degrees(np.arccos((np.trace(R.T @ chest({})) - 1) / 2))  # noqa: E731
    assert turn(chest(near)) < 5 < 6 < turn(chest(far)) < 23
    S = figure.state({"hips": {"at": (.1, .3, .5)}})
    hip, knee, foot = (S.matrix(f"left{n}")[0, :3, 3] for n in ("UpperLeg", "LowerLeg", "Foot"))
    assert .5 < hip[2] < .65 and abs(knee[2] - hip[2]) < .2 and abs(foot[1] - knee[1]) < .15 and foot[2] == pytest.approx(figure.state({}).matrix("leftFoot")[0, 2, 3])


@pytest.mark.parametrize("at, gives", [((-.15, -.4, .10), "knees"), ((-.2, -.30, 2.0), "heels"), ((-.15, -.85, 1.4), "back"), ((-.9, -.2, 1.35), "back")])
def test_the_whole_body_goes_for_what_an_arm_does_not_reach(figure, at, gives):
    S, stands = figure.state({"right hand": {"at": at, "with": "wrist"}}), figure.state({})
    where = lambda b, S=S: S.matrix(b)[0, :3, 3]  # noqa: E731
    assert np.allclose(where("rightHand"), at, atol=.02), where("rightHand")
    assert np.linalg.norm(where("rightHand") - where("rightUpperArm")) < .511
    hips, before = where("hips"), where("hips", stands)
    foot = [where(f"{s}Foot") - where(f"{s}Foot", stands) for s in ("left", "right")]
    lean = np.degrees(np.arccos(S.matrix("chest")[0, 2, 2] * 1.0)) if gives == "back" else 0.0
    if gives == "knees":
        assert hips[2] < before[2] - .3 and abs(hips[1] - before[1]) < .2
    elif gives == "heels":
        assert max(f[2] for f in foot) > .005 and hips[2] > before[2]
    else:
        assert lean > 15 and hips[2] > before[2] - .12
    act = figure.act({0: {}, 2: {"right hand": {"at": at}}, 4: {"right hand": None}}, alive=0)
    t = np.linspace(0, 6, 361)
    for b in ("hips", "rightHand", "head", "leftFoot"):
        p = act.state(t).matrix(b)[:, :3, 3]
        assert np.linalg.norm(np.diff(p, 2, axis=0), axis=1).max() * 3600 < 33, b
        assert np.allclose(p[0], p[-1], atol=2e-3)


@pytest.mark.parametrize("hands", [("right hand",), ("left hand", "right hand")])
def test_an_arm_stretches_out_before_the_body_comes_along(figure, hands):
    """As recordings of people who reach ahead have it (`rig.people.REACHES`), of a figure of any build: the shoulder stays where it is until the arm is all but straight, and then the chest turns
    with it first and bows for the rest; for two hands it can't turn, and bows."""
    c, B = figure.card, figure.rig.bones
    arm, hand = (B[c.side(c.body[k], "right")]["rest"][:3, 3] for k in ("arm", "hand"))
    long, stands = np.linalg.norm(hand - arm), figure.state({})
    where = lambda S, k, side="right": S.matrix(c.side(c.body[k], side))[0, :3, 3]  # noqa: E731
    first, chest = where(stands, "arm"), stands.matrix(c.body["chest"])[0, :3, :3]
    rows = []
    for far, came, *_ in people.REACHES:
        if far < .9:
            continue
        S = figure.state({h: {"at": tuple(float(v) for v in where(stands, "arm", h.split()[0]) + long * np.array([0.0, -far, 0.0])), "with": "wrist"} for h in hands})
        R = S.matrix(c.body["chest"])[0, :3, :3] @ np.linalg.inv(chest)
        assert float(first[1] - where(S, "arm")[1]) / long == pytest.approx(came, abs=.045), far
        assert np.linalg.norm(where(S, "hand") - where(S, "arm")) / long > .85
        rows.append((np.degrees(np.arctan2(R[1, 0], R[0, 0])), np.degrees(np.arctan2(-R[1, 2], R[2, 2]))))
    turned, bowed = np.array(rows).T
    if len(hands) == 1:
        assert (turned[1:] > bowed[1:]).all() and turned[0] < 6 and turned[2] > 8
    else:
        assert np.abs(turned).max() < 1 and bowed[-1] > 9
    assert bowed[0] < 3


@pytest.mark.parametrize("side", ["left", "right"])
def test_what_one_holds_to_ones_own_ear(tmp_path, side):
    """The hand comes there from its side, not past chin and mouth; and no head turns after what is there, as it does to what is as far round further off."""
    vrm.Source(small(tmp_path / "small.vrm")).write(tmp_path / "small")
    card, x = tmp_path / "small" / "small.card.toml", 1 if side == "left" else -1
    f = Figure(str(tmp_path / "small"))
    last = f.card.body["head"][-1][0]  # it has no skin to tell how large its head is
    middle, half = np.asarray(f.own_places["mouth"](f._at_rest)[0], float) + (0, .09, .05), np.array([.10, .12, .14])
    ear = (x * half[0] * .7, middle[1] + .3 * half[1], middle[2])
    card.write_text(card.read_text().replace('"mouth" = ', f'"{side} ear" = ["{last}", {", ".join(f"{v:.4f}" for v in ear)}]\n"mouth" = ', 1))
    f, hand, t = Figure(str(tmp_path / "small")), f"{side} hand", np.linspace(0, 3, 91)
    f.__dict__["_room"] = last, middle, half
    act = f.act({0: {hand: {"at": (0, -.36, 1.2)}}, 1.2: {hand: {"at": f"{side} ear"}}}, alive=0, seconds=3)
    p = (act.state(t).matrix(f.card.side(f.card.body["hand"], side))[:, :3, 3] - middle) / half
    beside = p[(np.linalg.norm(p, axis=1) < 1.8) & (t < 1.2)]
    assert len(beside) and (x * beside[:, 0] > .45).all(), beside.round(2)
    there = np.asarray(f.own_places[f"{side} ear"](f._at_rest)[0], float)
    look = lambda to: _yaw(f, f.act({0: {}, .3: {"gaze": tuple(f._to_scene(to))}}, alive=0, seconds=3).state(t), "head")[-1]  # noqa: E731
    mid = f.middle(f._at_rest)[0][0]
    eyes = np.array([f.state({"gaze": {"at": tuple(f._to_scene(mid + (.03 * x, far, 0))), "head": 0}}).matrix(f.card.eyes["left"][0])[0, :3, 1] for far in np.linspace(.35, .05, 240)])
    assert np.abs(np.diff(eyes, axis=0)).max() < .15  # it is let go of bit by bit as it comes nearer, behind one too
    assert abs(look(there + (.03 * x, 0, 0))) < .2 and abs(look(there + (.6 * x, .1, 0))) > .5


def test_any_moment_alone_is_the_moment_among_others(figure):
    act = figure.act({0: {}, 1: {"face": "happy", "right hand": {"at": "chin"}, "gaze": (1, -1, 1)}, 2: {"face": "sad"}})
    t = np.linspace(0, 2.5, 11)
    all_, one = act.points("face", t), np.concatenate([act.points("face", x) for x in t])
    assert np.allclose(all_, one, atol=1e-9)


def test_a_division_keeps_a_plane_and_its_border():
    P = np.array([(x, y, 0.) for y in range(3) for x in range(3)])
    D = Division([4] * 4, [0, 1, 4, 3, 1, 2, 5, 4, 3, 4, 7, 6, 4, 5, 8, 7], 2, corners_stay=True)
    Q = D(P)
    assert np.allclose(Q[:, 2], 0) and np.isclose(Q[:, 0].max(), 2) and len(D.sizes) == 64


def test_a_files_own_springs_are_drafted(tmp_path):
    s = vrm.Source(small(tmp_path / "small.vrm"))
    at = {n: i for i, n in s.names.items()}
    chain = [at[n] for n in ("leftIndexProximal", "leftIndexIntermediate", "leftIndexDistal")]
    s.springs = dict(springs=[dict(name="TailHair", colliderGroups=[0], joints=[dict(node=i, stiffness=1, dragForce=.4, gravityPower=1, hitRadius=.01) for i in chain])],
                     colliders=[dict(node=at["head"], shape=dict(sphere=dict(offset=[0, .1, 0], radius=.1)))], colliderGroups=[dict(colliders=[0])])
    got = tomllib.loads("\n".join(vrm._hanging(s)))["tail hair"]
    assert got["bones"] == ["leftIndexProximal", "leftIndexIntermediate"] and got["gives"] == [.5, .5]
    assert np.allclose(got["to"], s.turn @ s.at[chain[2]][:3, 3], atol=1e-4)
    assert got["before"] == [["head", *got["before"][0][1:4], .11]] and got["before"][0][3] == pytest.approx((s.turn @ s.at[at["head"]][:3, 3])[2] + .1, abs=1e-4)
    assert 1 < got["swings"][0] < 12 and 0 < got["swings"][1] < 1.5
    s.springs, s.loose = {}, dict(boneGroups=[dict(comment="", bones=chain[:1], stiffiness=1, gravityPower=0, dragForce=.4)])  # as VRM 0 has it
    got = tomllib.loads("\n".join(vrm._hanging(s)))
    assert [g["bones"] for g in got.values()] == [["leftIndexProximal", "leftIndexIntermediate"]]


def test_a_limb_that_its_rig_bends_needs_no_forearm_said():
    """A hand that is the rig's own control is put, and the arm comes after it; one that hangs from its arm is only reached by bending that."""
    body = {"arm": "arm.*", "hand": "hand.*", "chest": "chest"}
    bones = {"chest": {"parent": None}, "arm.L": {"parent": "chest"}, "hand.L": {"parent": None}}
    Card({"body": body}, bones)
    bones["fore.L"], bones["hand.L"] = {"parent": "arm.L"}, {"parent": "fore.L"}
    with pytest.raises(KeyError, match="no forearm"):
        Card({"body": body}, bones)
    Card({"body": body | {"forearm": "fore.*"}}, bones)
    with pytest.raises(KeyError, match="no arm"):
        Card({"body": {"hand": "hand.*", "chest": "chest"}}, bones)


@pytest.mark.parametrize("joints", [2, 3, 5, 8])
def test_a_limb_of_any_number_of_joints_gets_there(joints):
    """Its end is where it is put as near and as far as it reaches, every bone as long as it is, and put where it is at rest it is as it was."""
    rng = np.random.default_rng(joints)
    points = np.cumsum(np.concatenate([[(0, 0, 1)], rng.uniform((-.02, -.1, -.3), (.02, .1, -.15), (joints, 3))]), 0)
    bones = {f"b{i}": {"rest": np.block([[np.eye(3), p[:, None]], [np.zeros((1, 3)), np.ones((1, 1))]]), "parent": f"b{i - 1}" if i else None} for i, p in enumerate(points)}
    chain = lambda way: limbs.Chain(limbs.read({"leg": {"bones": list(bones), "bends": way}}, bones, None)["leg"], bones)  # noqa: E731
    chain = max(map(chain, ("forward", "back")), key=lambda c: c.angles @ c.first)  # as it is built

    def end(to, way=(0, 0, 0)):
        R = chain.bent(np.repeat(points[:1], len(to), 0), np.asarray(to, float), np.repeat(np.eye(3)[None], len(to), 0), np.tile(np.array(way, float), (len(to), 1)))
        at = points[0]
        for M, a, b in zip(R, points, points[1:]):
            assert np.allclose(M @ np.swapaxes(M, 1, 2), np.eye(3), atol=1e-12)
            at = at + M @ (b - a)
        return R, at
    long, near = float(chain.long), float(chain.near)
    ways = rng.normal(size=(40, 3))
    to = points[0] + ways / np.linalg.norm(ways, axis=1, keepdims=True) * np.linspace(near * 1.001 + 1e-3, long * .9999, 40)[:, None]
    assert np.allclose(end(to)[1], to, atol=1e-6)
    assert joints < limbs.CURLS or near < .2 * long  # a long one curls up
    R, _ = end(points[-1:])
    if np.ptp(chain.first) >= .5:
        assert np.allclose(np.stack(R), np.eye(3), atol=1e-7)
    far, _ = end(points[:1] + (0, -9, 0), (0, 0, 1))
    assert all(np.isfinite(M).all() for M in far)


@pytest.mark.parametrize("ways", [(1.4, 1.0, 0.0, -1.0, -1.4), (0.0, .79, 0.0, -.79, 0.0), (.6, .5, -.2, -.3, -.4, -.2)])
def test_a_long_limb_curls_up_from_however_it_is_built(ways):
    """At rest as it was, curled or wound as it may be, and from there down to a fifth of its length."""
    points = np.cumsum(np.array([(0, 0, 1)] + [(0, -np.sin(w) * .2, -np.cos(w) * .2) for w in ways]), 0)
    bones = {f"b{i}": {"rest": np.block([[np.eye(3), p[:, None]], [np.zeros((1, 3)), np.ones((1, 1))]]), "parent": f"b{i - 1}" if i else None} for i, p in enumerate(points)}
    chain = limbs.Chain(limbs.read({"trunk": {"bones": list(bones)}}, bones, None)["trunk"], bones)
    long, d = chain.long, np.linalg.norm(points[-1] - points[0])
    to = points[0] + (points[-1] - points[0]) / d * np.concatenate([[d], np.linspace(.2 * long, .999 * long, 60)])[:, None]
    R = chain.bent(np.repeat(points[:1], len(to), 0), to, np.repeat(np.eye(3)[None], len(to), 0), np.zeros((len(to), 3)))
    assert np.allclose(points[0] + sum(M @ (b - a) for M, a, b in zip(R, points, points[1:])), to, atol=2e-3 * long)
    assert np.allclose([M[0] for M in R], np.eye(3), atol=1e-6)


def _leg(knee: float, bends) -> limbs.Chain:
    at = [(0, 0, 1), (0, -knee, .5), (0, 0, 0)]
    bones = {f"b{i}": {"rest": np.block([[np.eye(3), np.array(p, float)[:, None]], [np.zeros((1, 3)), np.ones((1, 1))]]), "parent": f"b{i - 1}" if i else None} for i, p in enumerate(at)}
    return limbs.Chain(limbs.read({"leg": {"bones": list(bones), "bends": bends}}, bones, None)["leg"], bones)


@pytest.mark.parametrize("knee", [.2, .05, 0, -.05, -.2])
@pytest.mark.parametrize("bends, way", [("forward", -1), ("back", 1)])
def test_a_joint_goes_out_as_the_card_says_however_the_leg_is_built(knee, bends, way):
    c, one = _leg(knee, bends), np.eye(3)[None]
    R = c.bent(np.array([[0, 0, 1.]]), np.array([[0, 0, .3]]), one, np.zeros((1, 3)))
    assert (R[0][0] @ (0, -knee, -.5))[1] * way > .3


def test_a_limb_swings_all_the_way_round_and_its_joints_come_along():
    """A leg that is lifted forward, and on till it is up, has its knee up, and then back; nothing jumps on the way."""
    c, n = _leg(.1, "forward"), 400
    a = np.linspace(0, 3.0, n)
    to = np.stack([0 * a + .02, -.6 * np.sin(a), 1 - .6 * np.cos(a)], 1)
    knee = c.bent(np.tile([[0, 0, 1.]], (n, 1)), to, np.repeat(np.eye(3)[None], n, 0), np.zeros((n, 3)))[0] @ (0, -.1, -.5)
    assert np.linalg.norm(np.diff(knee, axis=0), axis=1).max() < .02
    assert knee[n // 2][2] > .2 and knee[0][1] < -.2


def test_a_creature_says_its_limbs_itself(figure, tmp_path):
    d = tmp_path / "small"
    shutil.copytree(figure.file.folder, d)
    card = d / "small.card.toml"
    text = card.read_text().split("[body]")[0]
    card.write_text(text + """[body]
hips = "hips"
chest = "chest"
head = [["neck", 0.3], ["head", 0.7]]
[limbs]
"* hoof" = { bones = ["*UpperLeg", "*LowerLeg", "*Foot"], stands = true, bends = "forward" }
"* feeler" = { bones = ["*Shoulder", "*UpperArm", "*LowerArm"], to = [0.67, 0, 1.45], bends = "back" }
""".replace('to = [0.67', f'to = [{figure.rig.bones["leftHand"]["rest"][0, 3]}'))
    it = Figure(str(d))
    assert it._controls.limbs == ("left hoof", "right hoof", "left feeler", "right feeler") and "left feeler" in it.words() and "hand" not in it.words()
    at = np.array([.25, -.3, 1.5])
    S = it.state({"hips": {"shift": (0, 0, -.2)}, "right hoof": {"at": (-.2, -.3, .1)}, "left feeler": {"at": tuple(at)}})
    stands = it.rig.bones["leftFoot"]["rest"][:3, 3]
    assert np.allclose(S.matrix("leftFoot")[0, :3, 3], stands, atol=1e-6)
    assert np.allclose(S.matrix("rightFoot")[0, :3, 3], (-.2, -.3, .1 + stands[2]), atol=1e-6)
    assert np.allclose(it._goes(S, "leftLowerArm", it.chains["left feeler"].end)[0], at, atol=1e-6)
    assert np.allclose(S.matrix("rightLowerArm")[0, :3, :3], np.eye(3) @ it.rig.bones["rightLowerArm"]["rest"][:3, :3], atol=1e-6)
    p = it.pose({"left hoof": {"at": (.1, 0, 0), "bends": "out", "turn": .2}})
    assert dict(p.mirrored().mirrored()) == dict(p) and any(c[0] == "right hoof" for c in p.mirrored())
    with pytest.raises(ValueError, match="says at, by, gives, holds, hits, bends"):
        it.pose({"left feeler": {"at": (0, 0, 1), "turn": 1}})
    with pytest.raises(ValueError, match="does not hang from"):
        limbs.read({"x": {"bones": ["leftFoot", "leftUpperLeg"]}}, it.rig.bones, None)
    with pytest.raises(KeyError, match="no bone"):
        limbs.read({"* x": {"bones": ["*UpperLeg", "*Paw"]}}, it.rig.bones, it.card.side)


def test_a_file_without_names_for_its_bones_gets_a_card_that_lists_them(tmp_path):
    whole = small(tmp_path / "small.vrm").read_bytes()
    n = struct.unpack("<I", whole[12:16])[0]
    g = json.loads(whole[20:20 + n])
    del g["extensions"]
    text = json.dumps(g).encode()
    text += b" " * (-len(text) % 4)
    (tmp_path / "plain.glb").write_bytes(b"glTF" + struct.pack("<II", 2, 0) + struct.pack("<I", len(text)) + b"JSON" + text + whole[20 + n:])
    d = vrm.Source(tmp_path / "plain.glb", height=.3, turn=90).write(tmp_path / "plain")
    card = (d / "plain.card.toml").read_text()
    assert "#     bspine" in card and "[body]" in card
    it = Figure(str(d))
    assert np.isclose(it.size[1][2] - it.size[0][2], .3) and it.size[0][0] > 0  # what looked to its front looks to its left
    it.sheet({"as it is": {}}, of="body", size=40)
    with pytest.raises(ValueError, match="no head"):
        it.sheet({"as it is": {}})


def test_a_palm_that_is_told_lies_flat_whatever_way_the_arm_comes(figure):
    """Down on a table, with nothing said of its fingers."""
    S = figure.state({"left hand": {"at": (.25, -.3, .8), "palm": "down", "flat": 1}})
    R = S.matrix("leftHand")[0, :3, :3] @ figure.hand("left").frame if figure.hand("left") else None
    assert R is not None and R[2, 2] < -.99


def test_a_word_of_its_own_turns_a_bone_that_the_model_turns_by_quaternions(figure, tmp_path):
    """As every bone of a glTF is, whatever else has turned it; and a bone by its own name."""
    d = tmp_path / "small"
    shutil.copytree(figure.file.folder, d)
    card = d / "small.card.toml"
    card.write_text(card.read_text().split("[own]")[0] + "\n[own]\nshrug = [\"leftShoulder turn.y .4\"]\nnods = [\"head turn.x .3\"]\n")
    it = Figure(str(d))
    turned = lambda pose, bone: np.linalg.norm(it.state(pose).matrix(bone)[0, :3, :3] - it.state({}).matrix(bone)[0, :3, :3])  # noqa: E731
    assert turned({"shrug": 1}, "leftShoulder") == pytest.approx(turned({"leftShoulder": {"turn": (0, .4, 0)}}, "leftShoulder"), abs=1e-9)
    assert turned({"shrug": 1}, "leftShoulder") > .3 and turned({"nods": 1}, "head") > .3  # the head, which looks and turns already


def test_an_expression_of_its_card_speaks_of_its_own_words(figure, tmp_path):
    d = tmp_path / "small"
    shutil.copytree(figure.file.folder, d)
    card = d / "small.card.toml"
    card.write_text(card.read_text().split("[own]")[0] + "\n[own]\nshrug = [\"leftShoulder turn.y .4\"]\n[expressions]\nhappy = { eyes = \"rest\", shrug = 0.5 }\n")
    it = Figure(str(d))
    up = lambda S: S.matrix("leftShoulder")[:, :3, :3]  # noqa: E731
    half, whole = (up(it.state({"shrug": v}))[0] for v in (.5, .25))
    assert np.allclose(up(it.state({"face": "happy"}))[0], half) and np.allclose(up(it.state({"face": {"happy": .5}}))[0], whole)
    act = it.act({0: {"face": "happy"}, 2: {"face": "sad"}, 4: {"face": "happy", "shrug": 0}}, alive=0)
    S = up(act.state([1, 2.6, 5]))
    assert np.allclose(S[0], half) and np.allclose(S[1], up(it.state({}))[0]) and np.allclose(S[2], S[1])


def test_a_limb_may_hang_from_another(figure, tmp_path):
    d = tmp_path / "small"
    shutil.copytree(figure.file.folder, d)
    card = d / "small.card.toml"
    card.write_text(card.read_text().split("[body]")[0] + """[body]
hips = "hips"
[limbs]
tip = { bones = ["leftLowerArm"], to = [9, 9, 9] }
upper = { bones = ["leftUpperArm", "leftLowerArm"], bends = "back" }
""".replace("[9, 9, 9]", str([float(v) for v in figure.rig.bones["leftHand"]["rest"][:3, 3]])))
    it = Figure(str(d))
    root = it.rig.bones["leftUpperArm"]["rest"][:3, 3]
    to = root + (.02, -.2, 2)
    S = it.state({"upper": {"at": tuple(root + (.02, -.2, .1))}, "tip": {"at": tuple(to)}})
    elbow, hand = (S.matrix(b)[0, :3, 3] for b in ("leftLowerArm", "leftHand"))
    assert elbow[1] < root[1] - .1 and np.allclose(np.cross(hand - elbow, to - elbow), 0, atol=1e-6)


def test_a_hand_that_is_told_anew_how_it_is_held_forgets_how_it_was_turned(figure):
    a = figure.act({0: {"right hand": {"at": (-.2, -.35, 1.2), "nod": 1.0}}, 1: {"right hand": {"at": (-.25, -.3, 1.0), "palm": "down", "fingers": "forward"}}})
    b = figure.act({0: {}, 1: {"right hand": {"at": (-.25, -.3, 1.0), "palm": "down", "fingers": "forward"}}})
    assert np.allclose(a.state(1.5).matrix("rightHand"), b.state(1.5).matrix("rightHand"), atol=1e-6)


def test_a_wrist_bends_as_a_wrist_does_and_an_elbow_goes_round_for_it(figure):
    """However the fingers are told to point: up in front of her, or back at her."""
    for fingers in ("up", "down", "back", "out", (0, 1, .1)):
        S = figure.state({"right hand": {"at": (-.15, -.3, 1.25), "with": "wrist", "fingers": fingers, "palm": "in" if fingers != "out" else "down"}})
        wrist, elbow = (S.matrix(b)[0, :3, 3] for b in ("rightHand", "rightLowerArm"))
        along = S.matrix("rightHand")[0, :3, :3] @ figure.rig.bones["rightHand"]["rest"][:3, :3].T @ figure.hand("right").along
        assert np.degrees(np.arccos(along @ (wrist - elbow) / np.linalg.norm(wrist - elbow))) < 100
        assert np.allclose(wrist, (-.15, -.3, 1.25), atol=1e-6)


def test_a_card_shares_a_turn_and_says_eyes_that_are_bones(figure, tmp_path):
    d = tmp_path / "small"
    shutil.copytree(figure.file.folder, d)
    card = d / "small.card.toml"
    text = card.read_text()
    a, b, e = text.index("[body]"), text.index("[eyes]"), text.index("[face]")
    left, right = (figure.eye(figure.state(), s)[0] for s in ("left", "right"))
    card.write_text(text[:a] + """[body]
hips = "hips"
chest = [["spine", 0.4], ["chest", 0.6]]
head = "head"
[eyes]
left = ["leftHand", %r, %r, %r]
right = ["rightHand", %r, %r, %r]
""" % (*map(float, left), *map(float, right)) + text[e:].split("[stands]")[0])
    it = Figure(str(d))
    turn = lambda pose, b: np.degrees(np.arccos(np.clip((np.trace(it.state(pose).matrix(b)[0, :3, :3] @ it.state().matrix(b)[0, :3, :3].T) - 1) / 2, -1, 1)))  # noqa: E731
    assert turn({"chest": {"nod": .5}}, "spine") == pytest.approx(np.degrees(.2), abs=1e-4) and turn({"chest": {"nod": .5}}, "chest") == pytest.approx(np.degrees(.5), abs=1e-4)
    assert turn({"head": {"turn": .5}}, "head") == pytest.approx(np.degrees(.5), abs=1e-4)
    assert turn({"gaze": {"at": (.4, -2, 1.6), "head": 0}}, "leftHand") > 3  # the bone that is its eye
    with pytest.raises(KeyError, match="nothing of 'small' to look at: 'face', 'body', 'hips', 'chest', 'head'"):
        it.sheet({"": {}}, of="heads")
    it.sheet({"": {}}, of="head", size=30)


def test_a_sheet_looks_where_its_poses_look(figure):
    a, b = (figure.sheet({"": {"gaze": {"at": at, "head": 1}}}, of="body", size=60) for at in ((-1, -1, 1.5), (1, -1, 1.5)))
    assert np.abs(a.astype(int) - b).max() > 20


def test_a_look_beside_a_gaze_is_of_that_gaze_alone(figure):
    from palladion.figures.words import look_anew

    c = figure._controls
    x, y = (("face", ("number", f"look {k}")) for k in "xy")
    said = {t: dict(c.pose(p)._says) for t, p in {0: {"gaze": (0, -1, 1)}, 1: {"gaze": (1, -1, 1), "look": (.3, 0)}, 2: {"brows": "up"}, 3: {"gaze": (0, -1, 1)}, 4: {"gaze": (0, -2, 1)}}.items()}
    look_anew(said, figure.stands)
    assert [s.get(x) for s in said.values()] == [None, .3, None, 0, None] and [s.get(y) for s in said.values()] == [None, 0, None, None, None]


def test_a_hand_has_weight(figure):
    """It sets out softly and comes in slowly, the shoulder before it; what is near is there sooner than what is far; it goes round evenly from over the
    head to the side; and it is where a pose has it."""
    up, side = (-.35, -.2, 1.75), "right side"
    act = figure.act({0: {"right hand": {"at": side}}, 1.5: {"right hand": {"at": up, "with": "wrist"}}, 3: {"right hand": {"at": side}}, 4: {"right hand": {"at": side, "by": (0, -.05, .05)}}}, alive=0)
    t = np.arange(0, 4.2, 1 / 60)
    S = act.state(t)
    hand, shoulder = (S.matrix(b)[:, :3, 3] for b in ("rightHand", "rightUpperArm"))
    pace = lambda p: np.linalg.norm(np.diff(p, axis=0), axis=1) * 60  # noqa: E731
    v = pace(hand)
    rises, falls, nods = (np.flatnonzero((v > .05) & (t[1:] > a) & (t[1:] < b)) for a, b in ((0, 1.7), (1.7, 3.15), (3.15, 4.2)))
    assert .6 < len(rises) / 60 < 1 and .6 < len(falls) / 60 < 1 and len(nods) / 60 < .4
    for rows, by in ((rises, .7), (falls, .55)):  # one that is raised goes up bent, and the hand last
        assert v[rows].max() < 2.5 * v[rows].mean()  # nowhere at once
        assert np.argmax(v[rows]) < by * len(rows)  # sooner fast than slow again
        assert np.abs(np.diff(v[rows])).max() < .35
    half = lambda p: np.argmax(np.linalg.norm(p - p[0], axis=1) > .5 * np.linalg.norm(p[108] - p[0]))  # noqa: E731
    assert half(shoulder) < half(hand) - 2  # and it goes a little further than it stays
    assert np.allclose(hand[t > 1.62][0], up, atol=2e-3)


def test_a_hand_goes_on_through_a_place_between_two_others(figure):
    """A pose between two others makes an arc of what they do; where it turns back, it stops."""
    a, b, c = (-.35, -.25, 1.1), (-.2, -.35, 1.3), (0, -.3, 1.4)
    t = np.arange(0, 3, 1 / 60)
    to = lambda p: {"right hand": {"at": p, "with": "wrist"}}  # noqa: E731

    def pace(*poses):
        act = figure.act({0: to(poses[0]), 1.4: to(poses[1]), 1.8: to(poses[2])}, alive=0)
        p = act.state(t).matrix("rightHand")[:, :3, 3]
        assert np.linalg.norm(p - poses[1], axis=1).min() < 8e-3 and np.allclose(p[-1], poses[2], atol=2e-3)
        return np.linalg.norm(np.diff(p, axis=0), axis=1) * 60
    v = pace(a, b, c)
    assert v[np.abs(t[1:] - 1.5) < .1].min() > .38 and np.abs(np.diff(v)).max() < .22
    assert pace(a, b, a)[np.abs(t[1:] - 1.5) < .1].min() < .05


def test_a_hand_never_jumps_whatever_its_places(figure):
    """From place to place, stopping or going on, near or on the other side of the shoulder: at no moment is it elsewhere than just before."""
    rng = np.random.default_rng(3)
    for _ in range(12):
        at = [tuple(p) for p in rng.uniform((-.65, -.45, .85), (.1, -.1, 1.75), (6, 3))]
        t = np.cumsum(rng.uniform(.15, .9, 6)) + .3
        act = figure.act({0: {"right hand": {"at": "right side"}}} | {float(s): {"right hand": {"at": p if k % 3 else "right hip" if k == 3 else p, "palm": "down", "fingers": "forward"}} for k, (s, p) in enumerate(zip(t, at))}, alive=0)
        s = np.arange(0, t[-1] + .3, 1 / 240)
        p = act.state(s).matrix("rightHand")[:, :3, 3]
        d = np.linalg.norm(np.diff(p, axis=0), axis=1) * 240
        assert np.abs(np.diff(d)).max() < .27 * max(d.max(), 1), (int(np.abs(np.diff(d)).argmax()), at, t)


def test_a_hand_goes_round_what_it_keeps_off(figure):
    """From the lap onto a table: over its near edge without a stop, and through it where nobody said to keep off."""
    from palladion.figures.figure import round_box

    here = copy.copy(figure)
    middle, half = np.array([0, -.62, .98]), np.array([.8, .32, .02])
    poses = {0: {"right hand": {"at": (-.18, -.16, .86)}}, 1.2: {"right hand": {"at": (-.2, -.42, 1.03)}}}
    t = np.linspace(0, 1.4, 141)

    def depth(f):
        """How far within the table's box the hand's own middle is at its deepest."""
        act = f.act(poses, alive=0)
        p = np.array([f._to_scene(v) for v in act.state(t).matrix(f.card.side(f.card.body["hand"], "right"))[:, :3, 3]])
        pace = np.linalg.norm(np.diff(p, axis=0), axis=1) * 100
        return (half + .03 - np.abs(p - middle)).min(1).max(), pace

    through, _ = depth(here)
    here.keeps_off = [(middle, np.eye(3), half)]
    past, pace = depth(here)
    assert through > .02 > past
    moves = np.flatnonzero(pace > .05)
    assert (pace[moves[0]:moves[-1]] > .05).all()  # and doesn't stop at the edge

    # The way round is on the box's edges, a hand's thickness off, and free; nothing where nothing is in the way.
    way = round_box((-.2, -.1, .8), (-.2, -.6, 1.05), middle, np.eye(3), half)
    assert len(way) == 1 and way[0] == pytest.approx([-.2, -.215, 1.085], abs=.04)
    assert len(round_box((-.2, -.6, .8), (-.2, -.6, 1.2), middle, np.eye(3), half)) == 2  # from right under it
    assert not len(round_box((-.2, -.5, 1.03), (.4, -.6, 1.03), middle, np.eye(3), half))  # along the top


def test_a_word_for_both_brows_moves_both(figure):
    """`browInnerUp` is one word, not `browIn` of a side."""
    bones = dict.fromkeys(("brow.L", "brow.R"), {"props": {}, "parent": None})
    c = Card({"body": {}, "face": {"browInnerUp": ["brow.* move.y .01"], "browInLeft": ["brow.L move.x .01"]}}, bones)
    assert [at for at, *_ in c.face["browInnerUp"]] == ["brow.L|location", "brow.R|location"] and len(c.face["browInLeft"]) == 1


def test_a_head_turned_aside_stays_level_on_a_body_that_leans(figure):
    S = figure.act({0: {"chest": {"nod": -.7}, "gaze": {"at": (3.0, -.5, 1.4), "head": 1}}}, alive=0).state(np.array([1.0]))
    head = figure.card.body["head"][-1][0]
    across = (S.matrix(head)[0, :3, :3] @ figure.rig.bones[head]["rest"][:3, :3].T)[:, 0]
    assert abs(across[2]) < .42  # it would be .7 by the turn alone


def test_a_limb_let_go_forgets_how_far_beside_its_side_it_was(figure):
    beside, side = ({"right hand": {"at": "right side", **more}} for more in ({"by": (-.15, -.1, .1)}, {}))
    A = figure.act({0: beside, 1.0: {"right hand": None}}, alive=0, seconds=3)
    hand = lambda S: S.matrix("rightHand")[-1, :3, 3]  # noqa: E731
    assert np.allclose(hand(A.state([2.9])), hand(figure.state(side)), atol=1e-6) and np.linalg.norm(hand(A.state([0.0])) - hand(figure.state(side))) > .1


def test_a_bust_has_a_hand_at_its_chin_and_starts(figure, tmp_path):
    """Arms and a head, and nothing below the chest."""
    d = tmp_path / figure.file.folder.name
    shutil.copytree(figure.file.folder, d)
    card, = d.glob("*.card.toml")
    card.write_text("\n".join(line for line in card.read_text().splitlines() if line.split("=")[0].strip().strip('"').split(" ")[-1] not in ("hips", "leg", "shin", "foot", "toes", "knee")))
    bust = Figure(str(d))
    assert not {"hips", "foot"} & set(bust.card.body)
    A = bust.act({.2: {"startled": 1}, .5: {"gaze": (2, 0, 1.6)}, 1.0: {"right hand": {"at": "chin"}}}, seconds=2)
    assert np.isfinite(A.state(np.linspace(0, 2, 21)).matrix("rightHand")).all()


def test_a_neck_gives_up_what_lies_behind(figure):
    head = figure.card.body["head"][-1][0]
    for at in ((.05, 1.5, .4), (.2, .6, .2), (0, -.3, -.5)):
        S = figure.act({0: {"gaze": {"at": at, "head": 1}}}, alive=0).state(np.array([1.0]))
        R = S.matrix(head)[0, :3, :3] @ figure.rig.bones[head]["rest"][:3, :3].T
        assert R[2, 2] > .55  # it isn't bent over farther than a neck goes


def test_a_head_does_not_bow_to_what_is_at_its_own_lips(figure):
    head = figure.card.body["head"][-1][0]
    mouth, chest = (np.asarray(figure.act({0: {}}, alive=0, seconds=1).where(p, 0)) for p in ("mouth", "chest"))
    up = []
    for at in (mouth + (0, -.03, -.03), chest + (0, -.45, 0)):
        S = figure.act({0: {"gaze": {"at": tuple(at), "head": .5}}}, alive=0).state(np.array([1.0]))
        up.append((S.matrix(head)[0, :3, :3] @ figure.rig.bones[head]["rest"][:3, :3].T)[2, 2])
    assert up[0] > .98 > .96 > up[1]


def test_an_act_says_where_a_part_is(figure):
    A = figure.act({0: {}, (1, 2): {"hips": {"shift": (.1, 0, 0)}}}, alive=0, seconds=3)
    assert np.allclose(np.subtract(A.where("head", 3), A.where("head", 0)), (.1, 0, 0), atol=.02) and len(A.where("right hand", 1)) == 3
    with pytest.raises(ValueError, match="where"):
        A.where("tail", 1)


def test_a_hand_goes_round_its_own_head(figure):
    figure, last = copy.copy(figure), figure.card.body["head"][-1][0]
    middle, half = figure.rig.bones[last]["rest"][:3, 3] + (0, -.03, .1), np.array([.12, .13, .15])
    figure.__dict__["_room"] = last, middle, half  # too few points here to be measured on
    A = figure.act({0: {"right hand": {"at": tuple(middle + (0, .01, 0)), "with": "wrist"}}}, alive=0)
    S = A.state(np.array([1.0]))
    head = S.matrix(last)[0, :3, :3] @ figure.rig.bones[last]["rest"][:3, :3].T
    assert np.linalg.norm(head.T @ (figure.wants["right hand"][0] - figure._goes(S, last, middle)[0]) / half) > .8


def _yaw(figure, S, bone):
    d = S.matrix(bone)[:, :3, :3] @ figure.rig.bones[bone]["rest"][:3, :3].T @ np.array([0.0, -1.0, 0.0])
    return np.unwrap(np.arctan2(d[:, 0], -d[:, 1]))


@pytest.mark.parametrize("angle", [1.2, 2.2, -2.7, np.pi])
def test_a_look_far_round_takes_chest_and_then_hips_along(figure, angle):
    """It gets there, however far round; the head sets out first, the chest after it, and nothing jumps."""
    c, at = figure.card, (3 * np.sin(angle), -3 * np.cos(angle), 1.5)
    act = figure.act({0: {"gaze": (0, -3, 1.5)}, .4: {"gaze": {"at": at, "head": .9}, "blink": False}}, alive=0, seconds=3)
    t = np.arange(0, 3, 1 / 60)
    S = act.state(t)
    head, chest, hips = (_yaw(figure, S, b) for b in (c.body["head"][-1][0], c.body["chest"], c.body["hips"]))
    assert abs(abs(head[-1]) - abs(angle)) < .62 and head[-1] * angle > 0  # the eyes do the rest
    assert abs(head[-1] - chest[-1]) < 1.35 and max(np.abs(np.diff(v)).max() for v in (head, chest, hips)) < .22
    assert abs(hips[-1]) < .3 if abs(angle) < 1.5 else .15 < abs(hips[-1]) < abs(chest[-1]) < abs(head[-1])
    k = [int(np.argmax(np.abs(v) > .5 * abs(v[-1]))) for v in (head, chest)]
    assert k[0] < k[1]


def test_feet_go_with_hips_that_turn(figure):
    """A little way round the one behind turns on its ball, its heel up, and both balls stay where they are. Further round it takes two steps: first the foot on the side that it
    turns to is lifted and set down, then the other, each while the first one stands and has the weight; and it stands on both, as far apart as before. Back it goes the same way."""
    still, feet = figure.act({0: {}}, alive=0).state([1.0]), {leg.side: (leg, figure.card.side(figure.card.body["foot"], leg.name.split(" ")[0])) for leg in figure.legs}
    ball = lambda S, side: figure._goes(S, feet[side][1], np.array([feet[side][0].end[0], feet[side][0].end[1] - feet[side][0].ball, feet[side][0].low]))  # noqa: E731
    high = lambda S, side: S.matrix(feet[side][1])[:, 2, 3] - still.matrix(feet[side][1])[0, 2, 3]  # noqa: E731
    looks_ = lambda at: figure.act({0: {"gaze": (0, -3, 1.4)}, .4: {"gaze": {"at": at, "head": 1}}, 3: {"gaze": (0, -3, 1.4)}}, alive=0, seconds=6)  # noqa: E731
    S = looks_((3, -.9, 1.4)).state([2.9])
    assert all(np.allclose(ball(S, side), ball(still, side), atol=.012) for side in (0, 1))
    assert _yaw(figure, S, feet[1][1])[0] > .02 and high(S, 1)[0] > .0002
    t = np.arange(0, 6, 1 / 60)
    for x in (1.0, -1.0):
        S, first = looks_((x, 3, 1.4)).state(t), 0 if x > 0 else 1
        up, hips = {side: high(S, side) for side in (0, 1)}, S.matrix(figure.card.body["hips"])[:, :3, 3]
        assert np.minimum(up[0], up[1]).max() < .012  # one of them stands
        for since, until, order in ((0, 2.9, (first, 1 - first)), (2.9, 6, (1 - first, first))):
            on = (t >= since) & (t < until)
            when = [t[on][np.argmax(up[side][on])] for side in order]
            assert when[0] + .15 < when[1] and all(up[side][on].max() > .025 for side in (0, 1))
            for side, at in zip(order, when):  # the hips are nearer to the foot that stands
                k = int(round(at * 60))
                far = [np.linalg.norm(hips[k, :2] - S.matrix(feet[s_][1])[k, :2, 3]) for s_ in (side, 1 - side)]
                assert far[1] < far[0]
        for side in (0, 1):  # what is on the ground doesn't turn or slide there
            down = (up[side][1:] < .002) & (up[side][:-1] < .002)
            assert np.abs(np.diff(_yaw(figure, S, feet[side][1])))[down].max() < .02 and np.linalg.norm(np.diff(ball(S, side), axis=0), axis=1)[down].max() < .004
        k = int(2.8 * 60)
        ends = [S.matrix(feet[side][1])[k, :2, 3] for side in (0, 1)]
        assert abs(np.linalg.norm(ends[0] - ends[1]) - 2 * abs(float(feet[0][0].end[0]))) < .02 and all(_yaw(figure, S, feet[side][1])[k] * x > .5 for side in (0, 1))
    sits = figure.act({0: {"gaze": {"at": (3, 1.5, 1.4), "head": 1}, "hips": {"at": (0, .1, .42)}}}, alive=0).state([1.0])
    assert abs(_yaw(figure, sits, figure.card.body["hips"])[0]) < .02 < .3 < _yaw(figure, sits, figure.card.body["chest"])[0]


def test_no_foot_goes_round_into_what_is_at_its_heels(figure):
    """Before a seat it looks back at that over its shoulder; for the same way round to what is further off it steps."""
    feet = [figure.card.side(figure.card.body["foot"], leg.name.split(" ")[0]) for leg in figure.legs]
    looks_ = lambda far: figure.act({0: {"gaze": {"at": (.15 * far, .36 * far, .3), "head": 1}}}, alive=0).state([2.0])  # noqa: E731
    still, near, off = figure.act({0: {}}, alive=0).state([2.0]), looks_(1), looks_(4)
    goes = [max(np.linalg.norm(S.matrix(f)[0, :2, 3] - still.matrix(f)[0, :2, 3]) for f in feet) for S in (near, off)]
    assert goes[0] < .02 < .08 < goes[1], goes
    assert _yaw(figure, near, figure.card.body["head"][-1][0])[0] > .6 and _yaw(figure, near, figure.card.body["hips"])[0] < .25


def test_who_waits_stands_on_one_leg_and_changes_by_steps(figure):
    """Through a whole round and into the next: the hips are over one foot or the other and seldom between, a foot that is on the ground stays there, and nothing jumps."""
    t = np.arange(0, 70, 1 / 30)
    act = figure.act({0: {}}, seconds=70)
    S, ends = act.state(t), {}
    for leg in figure.legs:
        M = S.matrix(figure.card.side(figure.card.body["foot"], leg.name.split(" ")[0]))
        ends[leg.side] = M[:, :3, 3]
        up = ends[leg.side][:, 2] - np.median(ends[leg.side][:, 2])
        slides = np.linalg.norm(np.diff(ends[leg.side][:, :2], axis=0), axis=1)
        assert slides[(up[1:] < .003) & (up[:-1] < .003)].max() < .006 and slides.max() < .03 and up.max() > .015
    hips = S.matrix(figure.card.body["hips"])[:, :3, 3]
    of = (hips[:, 0] - ends[1][:, 0]) / (ends[0][:, 0] - ends[1][:, 0])
    assert (np.abs(of - .5) > .12).mean() > .8 and (of > .5).any() and (of < .5).any()
    assert np.linalg.norm(np.diff(hips, axis=0), axis=1).max() < .012
    ahead = [np.ptp(ends[side][:, 1]) for side in (0, 1)]
    assert min(ahead) > .02
    again = figure.act({0: {}}, seconds=70).state(t[:3] + 61.0)
    assert np.allclose(again.matrix("leftFoot")[:, :3, 3], S.matrix("leftFoot")[:3, :3, 3], atol=3e-4)


def test_a_hand_that_nothing_is_said_of_lies_on_the_knee_of_one_who_squats(figure):
    leg = figure._leg
    act = figure.act({0: {}, (.2, 1.4): {"hips": {"shift": (0, -.05 * leg, -.6 * leg)}}, (1.8, 3): {"hips": {"shift": (0, 0, 0)}}}, alive=0, seconds=3.4)
    t = np.arange(0, 3.4, 1 / 60)
    S = act.state(t)
    for s in ("left", "right"):
        hand, knee = (S.matrix(f"{s}{b}")[:, :3, 3] for b in ("Hand", "LowerLeg"))
        k = int(1.6 * 60)
        assert np.linalg.norm(hand[k] - knee[k]) < .45 * leg and hand[k, 2] > knee[k, 2] and np.linalg.norm(hand[0] - knee[0]) > np.linalg.norm(hand[k] - knee[k])
        assert np.allclose(hand[-1], hand[0], atol=1e-3) and np.linalg.norm(np.diff(hand, axis=0), axis=1).max() < .04


def test_a_head_goes_on_to_what_it_goes_on_looking_at(figure):
    """At first a look is the eyes' for a good part; after a second or two the head has it. A share of none stays none."""
    for share, more in ((.45, True), (0, False)):
        S = figure.act({0: {"gaze": (0, -3, 1.5)}, .5: {"gaze": {"at": (1.8, -3, 1.5), "head": share}}}, alive=0, seconds=4).state([1.2, 3.8])
        a, b = _yaw(figure, S, "head")
        assert (b > 1.25 * a > .1) if more else abs(b - a) < .01


def test_a_head_that_shakes_at_somebody_shakes(figure):
    """Its turns are over its share of the look, whatever that is; chest and feet have none of them."""
    for share in (0, .5, 1):
        looks = {"gaze": {"at": (.3, -3, 1.5), "head": share}}
        S = figure.act({0: looks, 2: {"head": {"turn": -.35}}, 3: {"head": {"turn": .35}}, 4: {"head": {"turn": 0}}}, alive=0).state([1.4, 2.4, 3.4, 5])
        rest, aside, other, again = _yaw(figure, S, figure.card.body["head"][-1][0])
        assert rest - aside > .3 and other - rest > .3 and abs(again - rest) < .06
        assert np.ptp(_yaw(figure, S, figure.card.body["chest"])) < .03


def test_the_neck_does_most_of_a_look_aside_and_hips_the_least(figure):
    """As recordings of people have it who stand and look about: chest 13 and 35 degrees round, hips 6 and 15 with the head 60 and 90 round; and the feet stay for what is beside one."""
    c = figure.card
    turned_ = {}
    for far in (30, 60, 100):
        a = np.radians(far)
        S = figure.act({0: {"gaze": {"at": (3 * np.sin(a), -3 * np.cos(a), 1.5), "head": .7}}}, alive=0).state([3.0])
        turned_[far] = [np.degrees(_yaw(figure, S, b)[0]) for b in (c.body["head"][-1][0], c.body["chest"], c.body["hips"], c.side(c.body["foot"], "left"), c.side(c.body["foot"], "right"))]
    assert turned_[30][1] < 6 and turned_[60][1] < 18 and 20 < turned_[100][1] < 42
    assert turned_[60][2] < 8 and 6 < turned_[100][2] < 20
    assert turned_[60][0] - turned_[60][1] > 38 and turned_[100][0] > 75
    assert max(abs(v) for v in turned_[100][3:]) < 8


def test_a_look_may_leave_the_body_as_it_stands(figure):
    """Chest, hips and feet stay, those that have come round to something before too, and the head goes as far as a neck does."""
    c, last = figure.card, lambda S: [_yaw(figure, S, b)[-1] for b in (figure.card.body["head"][-1][0], figure.card.body["chest"], figure.card.body["hips"])]  # noqa: E731
    far, near = {"at": (3, .8, 1.5), "head": .9}, (0, -3, 1.5)
    head, chest, hips = last(figure.act({0: {"gaze": near}, .4: {"gaze": far | {"body": "still"}}}, alive=0, seconds=3).state([0.0, 2.9]))
    assert head > .7 and abs(chest) < .01 and abs(hips) < .01
    came = last(figure.act({0: {"gaze": near}, .4: {"gaze": far}}, alive=0, seconds=6).state([0.0, 5.9]))
    back = last(figure.act({0: {"gaze": near}, .4: {"gaze": far}, 3: {"gaze": {"at": near, "body": "still"}}}, alive=0, seconds=6).state([0.0, 2.9, 5.9]))
    assert came[1] > .5 and np.allclose(back[1:], came[1:], atol=.08) and back[0] < came[0] - .5
    first = last(figure.act({0: {"gaze": far | {"body": "still"}}}, alive=0).state([0.5]))
    assert abs(first[1]) < .01 and first[0] > .7
    with pytest.raises(ValueError, match="stay as they are, 'still'"):
        figure.pose({"gaze": {"at": near, "body": 0}})


def test_a_limb_that_is_let_go_is_where_it_was(figure):
    act = figure.act({0: {}, .8: {"right hand": {"at": (-.1, -.3, 1.2)}, "left foot": {"at": (.1, -.3, .2)}}, 2: {"right hand": None, "left foot": {"at": None}}}, alive=0)
    S = act.state([0.0, .9, 2.5])
    for part, side in (("hand", "right"), ("foot", "left")):
        p = S.matrix(figure.card.side(figure.card.body[part], side))[:, :3, 3]
        assert np.linalg.norm(p[1] - p[0]) > .05 and np.allclose(p[2], p[0], atol=2e-3)


@pytest.mark.parametrize("behind, then", [((0.05, 3, 1.5), (0, -3, 1.5)), ((-.3, 3, 1.5), (0, -3, 1.5)), ((1.5, 3, 1.5), (-1.5, 3, 1.5)), ((-1.5, 3, 1.5), (1.5, 3, 1.5)), ((0, 3, 1.5), None)])
def test_a_look_behind_goes_there_and_back_by_one_way(figure, behind, then):
    """Until nothing of it is left, however the trunk comes after the head; also to one who sits down or walks off meanwhile."""
    t = np.arange(0, 7, 1 / 60)
    for more in ({}, {3.4: {"hips": {"at": (0, .1, .42)}}, 5: {"hips": {"at": None}}}):
        poses = {0: {"gaze": (0, -3, 1.5)}, .6: {"gaze": {"at": behind, "head": .9}}, 2.6: {"gaze": None if then is None else {"at": then, "head": .9}}, 4.4: {"gaze": {"at": behind, "head": .9}}}
        S = figure.act({k: {**poses.get(k, {}), **more.get(k, {})} for k in sorted({*poses, *more})}, alive=0, seconds=7).state(t)
        for b in ("head", "chest", "hips"):
            v = np.unwrap(_yaw(figure, S, b))
            fast, jerks = (float(np.abs(np.diff(v, k)).max()) for k in (1, 2))
            assert fast < .36 and jerks < .18, (b, more, np.abs(np.diff(v)).argmax() / 60)
        assert np.linalg.norm(np.diff(S.matrix("leftHand")[:, :3, 3], axis=0), axis=1).max() < .12


def test_what_goes_all_the_way_round_it_is_given_up_behind_and_met_on_the_other_side(figure):
    round_ = lambda t: np.stack([2 * np.sin(1.5 * t), -2 * np.cos(1.5 * t), 1.4 + 0 * t], -1)  # noqa: E731
    t = np.arange(0, 6, 1 / 60)
    S = figure.act({0: {"gaze": {"at": round_, "head": 1}}}, alive=0, seconds=6).state(t)
    for b, most in (("head", .5), ("chest", .3), ("hips", .2)):
        assert np.abs(np.diff(np.unwrap(_yaw(figure, S, b)))).max() < most, b
    assert _yaw(figure, S, "head")[int(60 * 1.2)] > 1.2 and _yaw(figure, S, "head")[int(60 * 3.0)] < -.8


@pytest.mark.parametrize("bows", [60, 85, 90, 95, 120])
def test_hands_hang_from_one_who_bows_as_deep_as_it_goes(figure, bows):
    a, b = (figure.state({"hips": {"nod": -np.radians(x)}}) for x in (bows - .5, bows + .5))
    for s in ("left", "right"):
        p, q, top = a.matrix(f"{s}Hand")[0, :3, 3], b.matrix(f"{s}Hand")[0, :3, 3], a.matrix(f"{s}UpperArm")[0, :3, 3]
        assert np.linalg.norm(p - q) < .02 and p[2] < top[2] - .4 and (p[0] > 0) == (s == "left")


def test_a_limb_that_is_let_go_is_also_held_as_it_was(figure):
    told = {"right hand": {"at": (-.1, -.3, 1.2), "fingers": "up", "palm": "forward", "with": "pinch", "pinch": 1, "index": .4}}
    S = figure.act({0: {}, .8: told, 2: {"right hand": None}}, alive=0).state([0.0, 1.0, 2.5])
    for b in ("rightHand", "rightIndexProximal", "rightIndexIntermediate"):
        R = S.matrix(b)[:, :3, :3]
        assert np.abs(R[1] - R[0]).max() > .1 and np.allclose(R[2], R[0], atol=5e-3), b


def test_a_foot_on_a_step_stays_flat_as_the_body_goes_for_a_hand(figure):
    how = {"right foot": {"at": (-.12, -.25, .2)}}
    a, b = figure.state(how), figure.state({**how, "left hand": {"at": (.2, -.3, 2.1)}})
    assert np.allclose(a.matrix("rightFoot")[0, :3], b.matrix("rightFoot")[0, :3], atol=2e-3)
    assert b.matrix("leftFoot")[0, 2, 3] > a.matrix("leftFoot")[0, 2, 3] + .005


def test_what_of_a_hand_is_at_a_chin_may_be_said(figure):
    at = [figure.state({"right hand": {"at": "chin", **how}}).matrix("rightHand")[0, :3, 3] for how in ({}, {"with": "fingers"}, {"with": "palm"})]
    assert min(np.linalg.norm(a - b) for a, b in ((at[0], at[1]), (at[1], at[2]), (at[0], at[2]))) > .02


def test_a_hand_that_holds_and_is_relaxed_holds_as_much_as_is_said(figure):  # noqa: F811
    pose = lambda **how: figure.pose({"right hand": {"at": "right side", **how}})  # noqa: E731
    assert dict(pose(relaxed=1, hold=1)) == dict(pose(hold=1)) and dict(pose(relaxed=1, hold=.4)) == dict(pose(hold=.4))


@pytest.mark.parametrize("deg", [100, 140])
def test_one_who_walks_looks_back_over_its_shoulder(figure, deg):  # noqa: F811
    a, t = math.radians(deg), np.array([2.0])
    values = figure.act({.3: {"gaze": (30 * math.sin(a), -30 * math.cos(a), 1.5)}}, alive=0, seconds=4).inputs(t) | {("walk", ("held", "")): 1.0}
    S = figure.rig(figure.said(values, 1), 1)
    way = figure.middle(S)[1] @ [0.0, -1.0, 0.0]
    head = S.matrix(figure.card.body["head"][-1][0])[0, :3, :3] @ figure.rig.bones[figure.card.body["head"][-1][0]]["rest"][:3, :3].T @ [0.0, -1.0, 0.0]
    assert math.degrees(math.atan2(way[0, 0], -way[0, 1])) > 30 and math.degrees(math.atan2(head[0], -head[1])) > .6 * deg


def _with_a_trunk(F, monkeypatch):
    """It has too little skin to be measured on."""
    a, low = (np.asarray(F.rig.bones[k]["rest"], float)[:3, 3] for k in (F.card.side(F.card.body["arm"], "left"), F.card.body["hips"]))
    half = (a[2] - low[2]) / 2
    monkeypatch.setitem(F.__dict__, "_girth", (np.array([0.0, a[1], a[2] - half]), (-half, half), np.array([.95 * abs(a[0]), .8 * abs(a[0]), 0.0]), np.zeros(3)))


def test_an_elbow_keeps_out_of_its_own_trunk_whatever_a_pose_says_of_it(figure, monkeypatch):
    F, t = figure, np.linspace(0, 2, 41)
    _with_a_trunk(F, monkeypatch)
    middle, span, there, more = F._girth
    chest = F.card.body["chest"]
    for side, x in (("left", 1.0), ("right", -1.0)):
        shoulder = np.asarray(F.rig.bones[F.card.side(F.card.body["arm"], side)]["rest"], float)[:3, 3]
        long = float(np.linalg.norm(np.asarray(F.rig.bones[F.card.side(F.card.body["hand"], side)]["rest"], float)[:3, 3] - shoulder))
        at = lambda a, b, c: tuple(float(v) for v in shoulder + long * np.array([a * x, b, c]))  # noqa: B023, E731
        S = F.act({0: {f"{side} hand": {"at": at(-.35, -.45, -.3)}, f"{side} elbow": "in"}, 1.6: {f"{side} hand": {"at": at(-.6, -.45, .1)}, f"{side} elbow": "out"}}, alive=0, seconds=2).state(t)
        M = np.asarray(S.matrix(chest)) @ F.rig.bones[chest]["back"]
        elbow = np.asarray(S.matrix(F.card.side(F.card.body["forearm"], side)))[:, :3, 3]
        p = np.einsum("nji,nj->ni", M[:, :3, :3], elbow - M[:, :3, 3]) - middle
        wide, deep, behind = (there[k] + more[k] * np.clip(p[:, 2], *span) for k in range(3))
        q = np.hypot(p[:, 0] / wide, (p[:, 1] - behind) / deep)
        assert q[p[:, 2] < span[1] - .05].min() > .9, (side, q.min())


def test_an_elbow_comes_out_before_the_chest_on_whichever_side_of_the_middle_it_is_in_there(figure, monkeypatch):
    """Of an arm across to the other shoulder, whose elbow hangs: a hair more to the back and it would come out behind."""
    F, S = figure, figure.state({})
    _with_a_trunk(F, monkeypatch)
    shoulder, long = np.asarray(F.rig.bones[F.card.side(F.card.body["arm"], "left")]["rest"], float)[:3, 3], sum(F._arm_long("left"))
    to = long * np.array([[-.6, -.001, 0.0]])
    ways = [F._out_of_its_trunk(np.array([[0.0, np.sin(by), -np.cos(by)]]), shoulder[None], to, "left", S)[0] for by in (-.05, -.01, .01, .05)]
    ways = [w / np.linalg.norm(w) for w in ways]
    assert all(w[1] < -.2 for w in ways) and all(a @ b > .97 for a, b in zip(ways, ways[1:]))


def test_an_arm_whose_hand_has_no_fingers_keeps_out_of_the_trunk_too(figure, monkeypatch):
    F, went = figure, []
    _with_a_trunk(F, monkeypatch)
    monkeypatch.setitem(F.__dict__, "hand", lambda side: None)
    monkeypatch.setitem(F.__dict__, "_out_of_its_trunk", lambda way, *a: went.append(a[2]) or way)
    F.state({"right hand": {"at": (-.1, -.3, 1.1), "with": "wrist"}, "left hand": {"at": (.1, -.3, 1.1), "with": "wrist"}})
    assert {"left", "right"} <= set(went)


def test_a_hand_told_a_place_in_the_scene_does_not_go_into_the_body_that_leans_there(figure, monkeypatch):
    """What was before the chest is in it as the other hand has the trunk go far: the hand comes before that."""
    _with_a_trunk(figure, monkeypatch)
    middle, _, there, _ = figure._girth
    back = figure.rig.bones["chest"]["back"]

    def off(says):
        S = figure.state(says)
        x, y, _ = (np.linalg.inv(S.matrix("chest")[0] @ back) @ np.r_[S.matrix("rightHand")[0, :3, 3], 1])[:3] - middle
        return np.hypot(x / there[0], (y - there[2]) / there[1]), y
    at = tuple(middle + (-.3 * there[0], there[2] - 1.3 * there[1], 0.0))
    assert np.allclose(figure.state({"right hand": {"at": at, "with": "wrist"}}).matrix("rightHand")[0, :3, 3], at, atol=.01)  # where nothing is in its way it is there
    deep, y = off({"right hand": {"at": at, "with": "wrist"}, "left hand": {"at": (.2, -.85, 1.4), "with": "wrist"}})
    assert deep > .85 and y < .4 * there[1]
    for into in (-.8, -.5, -.1, 0, .3):  # a place that is in it from the first
        deep, y = off({"right hand": {"at": tuple(middle + (-.1 * there[0], there[2] + into * there[1], 0.0)), "with": "wrist"}})
        assert deep > .8 and y < 0
    S = figure.state({})
    for v in np.linspace(-1.2, 1.2, 49):  # on its very middle line too
        to = (S.matrix("chest")[0] @ back @ np.r_[middle + (0, there[2] + v * there[1], 0), 1])[None, :3]
        by = figure._before_its_trunk(to, "right", S)[0]
        assert np.isfinite(by).all() and (abs(v) > .999) == (np.linalg.norm(by) < 1e-6) and np.linalg.norm(by) < 2.1 * there[1]


def test_who_greets_somebody_raises_the_brows_and_then_smiles(figure):
    now_ = figure.act({0: {}, 1.0: {"greets": 1}}, alive=0, seconds=4).values(t := np.linspace(0, 4, 401))
    brows, warm = (now_["gaze", ("greets", k)] for k in ("brows", "warm"))
    rises = [t[np.argmax(v > .5 * v.max())] - 1.0 for v in (brows, warm)]
    assert 0 < rises[0] < rises[1] < .8 and brows.max() > .9 and max(v[t < 1.0].max() for v in (brows, warm)) < 1e-9
    assert max(v[-20:].max() for v in (brows, warm)) < .05  # and it passes by itself


def test_the_drawing_that_is_there_with_nothing_else_may_be_said_alone(figure):
    a, b = (figure.state({"right hand": d}).matrix("rightIndexProximal")[0] for d in ("relaxed", {"relaxed": .8}))
    assert np.allclose(a, b)


def test_a_face_that_is_held_is_never_quite_the_same_and_nothing_stays_nothing(figure):
    from palladion.figures.figure import held_faces
    t = np.linspace(0, 20, 801)
    told = {("left brow", ("drawing", "up")): 2.0 + 0 * t, ("mouth", ("drawing", "smile")): 1.0 + 0 * t, ("mouth", ("drawing", "oh")): 0.0, ("face", ("number", "blink")): 1.0 + 0 * t, ("chest", "nod"): .3 + 0 * t}
    was = dict(told)
    held_faces(told, t, 3, 1.0)
    for c in list(told)[:2]:
        assert .02 < np.std(told[c] / was[c]) < .15 and abs(np.mean(told[c] / was[c]) - 1) < .05 and np.abs(np.diff(told[c] / was[c])).max() < .02
    assert told["mouth", ("drawing", "oh")] == 0.0 and all(np.array_equal(told[c], was[c]) for c in list(told)[3:])
