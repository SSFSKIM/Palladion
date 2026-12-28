"""`python3 -m palladion.figures.audition rain`: whether a figure is ready to act, before anybody films it. It lists what its card and its files lack, tries what every
film asks of it (each word of its face, limbs that go far, eyes that close), and writes pages of pictures to look at. What it measures it measures by the figure's own
size, so that a mouse and an elephant are asked the same. `tools/figures/audition/scene.py` is the film that belongs to it."""
import argparse
import json
import sys
import time
from pathlib import Path

import numpy as np

from . import sheet
from .figure import Figure, _FOUR
from .words import FACE, SIDED, WHOLE

#: Without these a figure can't do what any story asks of one that has a face.
NEEDS = ("eyeBlink", "eyeWide", "eyeSquint", "browDown", "browInnerLift", "browOuterUp", "jawOpen", "mouthSmile", "mouthFrown", "mouthPucker", "mouthFunnel", "mouthStretch", "mouthPress", "mouthUpperUp",
         "mouthLowerDown", "mouthRollLower")
BODY = ("hips", "chest", "neck", "head", "shoulder", "arm", "forearm", "hand", "leg", "shin", "foot")
PLACES = ("mouth", "chin", "forehead", "left cheek", "right cheek", "left ear", "right ear", "chest", "belly", "left hip", "right hip", "nape")
MOUTHS = ("mouth", "muzzle", "nose", "bill", "beak")
DEAD = .004        # of the face's width: a word of the face that moves its skin by less is not seen
LARGE = 70e6       # bytes of its files together, as the library takes them
TORN, SHUT = 2.6, .3  # how many times as long an edge becomes that is drawn out like gum, or as short as one that folds in


def food_of(figure) -> tuple:
    """Where on the ground what has no hands takes something with its mouth: the place that its card has for it, else a little ahead of where its mouth is."""
    if "food" in figure.own_places:
        return tuple(round(float(v), 4) for v in figure.own_places["food"](figure._at_rest)[0])
    return (0.0, float(figure.size[0][1]) - .12 * float(figure.size[1][2] - figure.size[0][2]) / 1.65, 0.0)


def bends(figure, s) -> dict:
    """Poses that go as far as films do; `s`: its height over that of a grown person."""
    if not figure._controls.hands:
        at_ground = {"looks down": {"gaze": (0, -1.2 * s, 0)}, "looks up and round": {"gaze": (2 * s, -.6 * s, 2 * s)}}
        eats = {"eats": {"head": {"at": food_of(figure), "with": mouth}}} if (mouth := next((n for n in MOUTHS if n in figure.own_places), None)) and figure.chains else {}
        room = .8 * max(float(figure.own_places["belly"](figure._at_rest)[0][2]) - figure.card.ground, 0.0) if "belly" in figure.own_places else float("inf")  # one whose belly is on the ground goes no lower
        return {"stands": {}, **at_ground, **eats, "low": {"hips": {"shift": (0, 0, -min(.12 * float(figure.size[1][2]), room))}}, "rises": {"chest": {"nod": .3}}, "turns": {"chest": {"turn": .35}, "head": {"turn": .5}},
                **{w: {w: 1} for w in figure._controls.words}}
    p = lambda x, y, z: (x * s, y * s, z * s)  # noqa: E731
    return {
        "stands": {}, "arms up": {"right hand": {"at": p(-.28, -.05, 2.0)}, "left hand": {"at": p(.28, -.05, 2.0)}}, "arms wide": {"right hand": {"at": p(-.85, -.1, 1.35)}, "left hand": {"at": p(.85, -.1, 1.35)}},
        "arms folded across": {"right hand": {"at": p(.13, -.21, 1.20)}, "left hand": {"at": p(-.12, -.19, 1.13)}}, "a hand at the chin": {"right hand": {"at": "chin"}, "left hand": {"at": "left hip"}},
        "a knee up": {"left foot": {"at": p(.12, -.30, .38)}}, "a long step": {"left foot": {"at": p(.10, -.42, 0)}, "right foot": {"at": p(-.10, .38, .05)}, "hips": {"shift": p(0, 0, -.12)}},
        "sits": {"hips": {"at": p(0, .12, .46)}}, "crouches": {"hips": {"shift": p(0, .05, -.42)}, "chest": {"nod": -.5}}, "bows": {"hips": {"nod": -.7}, "chest": {"nod": -.4}},
        "looks over the shoulder": {"gaze": p(1.2, 2.2, 1.5)}, "looks up": {"gaze": p(.3, -1.2, 3.2), "head": {"nod": .3}}, "looks down": {"gaze": p(0, -.35, .1), "head": {"nod": -.4}},
        "leans aside": {"chest": {"tilt": .4}, "head": {"tilt": .4}}}


HANDS = {"loose": {}, "flat": {"hands": "flat"}, "open": {"hands": "open"}, "fist": {"hands": "fist"}, "points": {"hands": "point"}, "pinches": {"hands": "pinch"}}


def bones_of(figure):
    """The bones that a card names, for what it says of a body with hands."""
    out = {}
    for n in BODY:
        out[n] = n in figure.card.body
    return out


def lacks(figure) -> tuple[list, list]:
    """What stands against it, and what it does without: `(must, may)`."""
    must, may, c = [], [], figure.card
    size = sum(f.stat().st_size for f in figure.file.folder.iterdir() if f.is_file()) if hasattr(figure.file, "folder") else 0
    if size > LARGE:
        may.append(f"its files are {size / 1e6:.0f} MB together, over {LARGE / 1e6:.0f}")
    if not figure.sees:
        must.append("no [eyes]: it looks at nothing")
    if not any(n in figure.own_places for n in (("mouth",) if figure._controls.hands else MOUTHS)):
        must.append("no place `mouth`: nothing can be eaten, drunk or smelled")
    if not c.breath:
        must.append("no `breath`: it stands dead")
    faceless = [n for n in NEEDS if figure._controls.lacks(n)]
    if figure._controls.hands:
        must += [f"[body] names no {n}" for n, there in bones_of(figure).items() if not there and n not in ("forearm", "shin")]
        gone = [f for f in ("thumb", *_FOUR) if f not in c.fingers]
        (must if len(gone) == 5 else may).extend([f"[fingers] without {', '.join(gone)}"] if gone else [])
        may += [f"no place `{n}`" for n in PLACES if n not in figure.own_places and n != "mouth"]
        if faceless:
            may.append("no word of its face for " + ", ".join(faceless))
        if "eyeBlink" in faceless or "jawOpen" in faceless:
            must.append("eyes that don't close or a mouth that doesn't open")
    else:
        if not any(limb.stands for limb in c.limbs.values()) and not c.data.get("goes"):
            must.append("nothing that it stands or goes on: no limb with `stands`, no [goes]")
        if "eyeBlink" in faceless:
            may.append("its eyes don't close")
        if "jawOpen" in faceless:
            may.append("its mouth doesn't open")
        if not c.own:
            may.append("no words of its own in [own]: ears, a tail, wings, what tells its mood from afar")
    return must, may


def _meshes(figure):
    return [n for n in figure.file.skins.meshes if n not in figure.card.hidden]


def _points(figure, S):
    """For each mesh its points in each row of a state."""
    return {n: np.asarray(figure.file.skins.points(n, S, "cage"), float) for n in _meshes(figure)}


def dead(figure) -> list:
    """The words of its face that move next to nothing, with how far each goes as a share of the face's width."""
    names = [n for n in (*[x + s for x in SIDED for s in ("Left", "Right")], *WHOLE) if n in FACE and not n.startswith("tears") and not figure._controls.lacks(n)]  # tears move nothing of a face
    if not names:
        return []
    P = _points(figure, figure.posed({"rest": {}} | {n: {n: 1} for n in names}))
    wide = .145 * _tall(figure) / 1.65 if figure._controls.hands else .25 * float(max(figure.size[1] - figure.size[0]))
    far = np.max([np.linalg.norm(p[1:] - p[:1], axis=2).max(1) for p in P.values() if p.shape[1]], 0) / wide
    return [(n, float(f)) for n, f in zip(names, far) if f < DEAD]


def _tall(figure):
    low, high = figure.size
    return float(high[2] - low[2])


def stretched(figure, poses: dict) -> list:
    """For each pose what share of the surface of its worst mesh is drawn out like gum or folded in: `[(share, mesh, pose), ...]`, the worst first."""
    out, P = [], _points(figure, figure.posed({"at rest": {}} | poses))
    for n, p in P.items():
        way, part = figure.file.drawn(n, 0)
        p = way(p) if way else p
        T = part.tris
        long = lambda q: np.stack([np.linalg.norm(q[T[:, i]] - q[T[:, (i + 1) % 3]], axis=1) for i in range(3)], 1)  # noqa: E731
        rest = long(p[0])
        area = np.linalg.norm(np.cross(p[0][T[:, 1]] - p[0][T[:, 0]], p[0][T[:, 2]] - p[0][T[:, 0]]), axis=1)
        whole = area.sum()
        for pose, q in zip(poses, p[1:]):
            by = long(q) / np.maximum(rest, 1e-9)
            out.append((float(area[(by > TORN).any(1) | (by < SHUT).all(1)].sum() / max(whole, 1e-12)), n, pose))
    return sorted(out, reverse=True)


def eye_left_open(figure) -> float | None:
    """What of the open eyes one still sees where they are shut, 0 to 1. None: which of its meshes are the eyes isn't known."""
    c = figure.card
    heads = {b for b, _ in c.body.get("head", ())}
    if figure._controls.lacks("eyeBlink") or not ("bone" in c.eyes or c.eyes.get("left", [None])[0] not in heads):  # painted ones are other pictures as they shut
        return None
    eyes = [n for n in _meshes(figure) if any(w in n.lower() for w in ("eye", "iris", "sclera", "cornea")) and not any(w in n.lower() for w in ("brow", "lash", "lid", "ring", "wear", "glass", "dots"))]
    if not eyes:
        return None
    S = figure.posed({"open": {}, "shut": {"eyes": "shut"}})
    look, clear = figure.view(S, "face", None, 0.0), {*figure.card.hidden, *c.data.get("clear", ())}
    both, without = (sheet.shots(figure.file, S, look, 320, 320, hidden=clear | {*out}) for out in ((), eyes))
    seen = [int((np.abs(a.astype(int) - b).max(2) > 6).sum()) for a, b in zip(both, without)]
    return seen[1] / seen[0] if seen[0] else None


def audition(name, out) -> dict:
    """All of it, into a folder: `face.png`, `body.png` and `behind.png`, `near.png` and `aside.png` (hands at its head), `hands.png`, and `says.json`. The page of numbers comes back."""
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    began = time.perf_counter()
    try:
        F = Figure(name)
    except Exception as e:
        return dict(name=str(name), must=[f"it doesn't open: {type(e).__name__}: {e}"], may=[])
    must, may = lacks(F)
    s = _tall(F) / 1.65
    poses = bends(F, s)
    try:
        F.posed(poses)
    except Exception:  # what a pose is answered with is a line of the page
        for n, pose in [*poses.items()]:
            try:
                F.posed({n: pose})
            except Exception as e:
                must.append(f"{n}: {type(e).__name__}: {str(e)[:200]}")
                del poses[n]
    still = dead(F)
    if still:
        may.append("words of its face that move next to nothing: " + ", ".join(f"{n} {f:.4f}" for n, f in still))
    worst = [w for w in stretched(F, poses) if w[0] > .01]
    may += [f"{pose}: {share:.0%} of {mesh} is drawn out or folded in" for share, mesh, pose in worst[:8]]
    left = eye_left_open(F)
    if left is not None and left > .06:
        must.append(f"shut eyes leave {left:.0%} of the eyes to be seen")
    meshes = _meshes(F)
    says = dict(name=F.name, tall=round(_tall(F), 3), triangles=int(sum(len(F.file.drawn(n, 0)[1].tris) for n in meshes)), meshes=len(meshes), bones=len(F.rig.bones), must=must, may=may,
                worst=[dict(share=round(a, 4), mesh=m, pose=p) for a, m, p in worst[:20]], eyes_left_open=left, words=F.words())
    if F.card.face and "head" in F.card.body:
        F.sheet(path=out / "face.png")
    for path, aside in (("body.png", .5), ("behind.png", 3.6)):
        F.sheet(poses, out / path, 5, 380, of="body", aside=aside, wide=1.5 * _tall(F) if F._controls.hands else None)
    if F._controls.hands and "mouth" in F.own_places:
        near = {f"at {n}": {"left hand": {"at": n}} for n in ("mouth", "chin", "left cheek", "left ear", "forehead", "nape") if n in F.own_places} | {"fingers at the mouth": {"left hand": {"at": "mouth", "with": "fingers"}}, "hushes": {"left hand": {"at": "mouth", "point": 1}}}
        for path, aside in (("near.png", .4), ("aside.png", 1.4)):
            F.sheet(near, out / path, 8, 240, of="face", wide=.42 * s, aside=aside)
    if F._controls.hands:
        up = {f"{side} hand": {"at": (x * s, -.42 * s, 1.15 * s), "palm": "in", "fingers": "up"} for side, x in (("right", -.2), ("left", .2))}
        F.sheet({n: {k: up[k] | ({} if not says else {says["hands"]: 1}) for k in up} for n, says in HANDS.items()}, out / "hands.png", 6, 300, of="right hand", wide=.42 * s, aside=.9)
    says["seconds"] = round(time.perf_counter() - began, 1)
    (out / "says.json").write_text(json.dumps(says, indent=1, ensure_ascii=False))
    return says


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(prog="python3 -m palladion.figures.audition", description=__doc__)
    parser.add_argument("figures", nargs="+", help="names or folders of figures")
    parser.add_argument("--out", default="audition", help="the folder that gets one folder for each")
    asked, bad = parser.parse_args(argv), 0
    for name in asked.figures:
        says = audition(name, Path(asked.out) / Path(name).name)
        bad += bool(says["must"])
        print(f"{says['name']}: {'NOT READY' if says['must'] else 'ready'}" + (f"; {says['tall']} m, {says['triangles']} triangles, {says['meshes']} meshes, {says['bones']} bones, {says['seconds']} s" if "tall" in says else ""))
        for kind in ("must", "may"):
            for line in says[kind]:
                print(f"  {kind}: {line}")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
