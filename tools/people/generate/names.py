"""Finds out which bone is which by where it is, and says so in the file.

    python3 names.py raw.glb out.glb            a person: VRM's names, so that `palladion.figures` writes the whole card
    python3 names.py raw.glb out.glb --creature four legs, two, a tail, a neck: names by place, and a draft of the card beside it (out.card.toml)

A rigger that has learnt from many files gives good places and weights but no names, and now and then a bone twice. The names here come from the
tree and the places alone: feet are the ends that reach the ground on each side, hands the ends that spread into fingers or reach farthest out,
the head is the highest thing that hangs from where the arms do. What lies on a named bone again is laid into it with its weights."""

from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np

import glb
from bones import skeleton

SIDES = ("left", "right")
FINGERS = ("Index", "Middle", "Ring", "Little")


class Tree:
    """The bones with their places (x to its left, y behind it, z up) and how much of the surface each moves."""

    def __init__(self, names, parents, places, weights):
        self.names, self.parents, self.places, self.weights = list(names), list(parents), np.asarray(places, float), np.asarray(weights, float)

    def kids(self, i):
        return [c for c, p in enumerate(self.parents) if p == i]

    def up(self, i):
        """From a bone to its root, itself first."""
        out = [i]
        while self.parents[out[-1]] >= 0:
            out.append(self.parents[out[-1]])
        return out

    def below(self, i):
        out = [i]
        for b in out:
            out += self.kids(b)
        return out

    def ends(self):
        return [i for i in range(len(self.names)) if not self.kids(i)]

    def meet(self, a, b):
        above = set(self.up(a))
        return next(i for i in self.up(b) if i in above)

    def path(self, top, end):
        """The bones under `top` on the way to `end`, `end` last."""
        way = self.up(end)
        return way[: way.index(top)][::-1]

    def without(self, gone, into):
        """The same without some bones: `into` says who takes the weights of each; children go to the parent."""
        for i in gone:
            self.weights[:, into[i]] += self.weights[:, i]
        keep = [i for i in range(len(self.names)) if i not in gone]

        def above(i):
            p = self.parents[i]
            if p in gone and i not in self.up(into[p]):  # what hung from it hangs from who took its place
                return into[p]
            while p in gone:
                p = self.parents[p]
            return p

        number = {i: k for k, i in enumerate(keep)}
        parents = []
        for i in keep:
            p = above(i)
            parents.append(number[p] if p >= 0 else -1)
        return Tree([self.names[i] for i in keep], parents, self.places[keep], self.weights[:, keep])


def spread_out(tree, i):
    """How many chains of two or more hang from a bone: a hand has some."""
    return sum(1 for c in tree.kids(i) if tree.kids(c))


def person(tree, points):
    """VRM's names by bone, {number: name}."""
    P, low, tall = tree.places, points[:, 2].min(), np.ptp(points[:, 2])
    ends, said = tree.ends(), {}
    feet = {}
    for s, sign in zip(SIDES, (1, -1)):
        near = [e for e in ends if sign * P[e, 0] > 0.01 * tall and P[e, 2] < low + 0.12 * tall]
        if not near:
            raise ValueError(f"no bone of it reaches the ground on its {s}")
        feet[s] = max(near, key=lambda e: (len(tree.up(e)), -P[e, 2]))
    hips = tree.meet(*feet.values())
    for s, sign in zip(SIDES, (1, -1)):
        way = tree.path(hips, feet[s])
        # The knee is the joint nearest to half way between the hip and the ankle.
        way = [i for i in way if P[i, 2] < P[hips, 2] + 0.05 * tall]
        ankle = next((k for k, i in enumerate(way) if P[i, 2] < low + 0.13 * tall), len(way) - 1)
        said |= {way[0]: s + "UpperLeg", way[ankle]: s + "Foot"}
        between = way[1:ankle]
        if between:
            half = (P[way[0], 2] + P[way[ankle], 2]) / 2
            said[min(between, key=lambda i: abs(P[i, 2] - half))] = s + "LowerLeg"
        if ankle + 1 < len(way):
            said[way[-1]] = s + "Toes"
    legs = {i for s in SIDES for i in tree.path(hips, feet[s])}
    hands = {}
    for s, sign in zip(SIDES, (1, -1)):
        far = [i for i in range(len(P)) if i not in legs and i != hips and sign * P[i, 0] > 0.08 * tall]
        if not far:
            raise ValueError(f"no bone of it reaches out to its {s}")
        open_ = [i for i in far if spread_out(tree, i) >= 2]
        hands[s] = max(open_, key=lambda i: sign * P[i, 0]) if open_ else max((i for i in far if not tree.kids(i)), key=lambda i: sign * P[i, 0])
    chest = tree.meet(*hands.values())
    if chest == hips:
        raise ValueError("its arms hang from its hips: no chest between them")
    for s in SIDES:
        way = tree.path(chest, hands[s])
        said[way[-1]] = s + "Hand"
        way = way[:-1]
        if len(way) >= 3:
            said[way[0]] = s + "Shoulder"
            way = way[1:]
        if way:
            said[way[0]] = s + "UpperArm"
        if len(way) > 1:
            half = (P[way[0]] + P[hands[s]]) / 2
            said[min(way[1:], key=lambda i: np.linalg.norm(P[i] - half))] = s + "LowerArm"
        fingers(tree, hands[s], s, said)
    tops = [e for e in ends if chest in tree.up(e) and e not in {b for s in SIDES for b in tree.below(tree.path(chest, hands[s])[0])}]
    way = tree.path(chest, max(tops, key=lambda e: P[e, 2]))
    mass = tree.weights.sum(0)
    if len(way) > 1:  # a bone at the very top moves nothing: the head is what moves most above the first
        head = max(way[1:], key=lambda i: mass[i])
        said |= {way[0]: "neck", head: "head"}
    else:
        said[way[0]] = "head"
    trunk = tree.path(hips, chest)
    said[hips] = "hips"
    said[trunk[0]] = "spine"
    if len(trunk) > 1:
        said[trunk[-1]] = "upperChest" if len(trunk) > 2 else "chest"
    if len(trunk) > 2:
        said[trunk[len(trunk) // 2]] = "chest"
    return said


def fingers(tree, hand, side, said):
    P = tree.places
    chains = []
    for c in tree.kids(hand):
        chain = [c]
        while tree.kids(chain[-1]):
            chain.append(max(tree.kids(chain[-1]), key=lambda i: len(tree.below(i))))
        if len(chain) >= 2:
            chains.append(chain)
    if len(chains) < 3:
        return
    # The thumb goes another way than the rest, and begins nearer to the wrist.
    ways = np.array([P[c[-1]] - P[c[0]] for c in chains])
    ways /= np.linalg.norm(ways, axis=1, keepdims=True)
    odd = [1 - float(np.median(ways @ w)) - 2 * 0 for w in ways]
    near = np.array([np.linalg.norm(P[c[0]] - P[hand]) for c in chains])
    thumb = int(np.argmax(np.array(odd) - 0.8 * near / near.max()))
    rest = sorted((c for i, c in enumerate(chains) if i != thumb), key=lambda c: np.linalg.norm(P[c[0]] - P[chains[thumb][0]]))
    for name, chain in [("Thumb", chains[thumb]), *zip(FINGERS if len(rest) >= 4 else FINGERS[: len(rest)], rest)]:
        for part, bone in zip(("Metacarpal", "Proximal", "Distal") if name == "Thumb" else ("Proximal", "Intermediate", "Distal"), chain[-3:]):
            said[bone] = side + name + part


def once(tree, said, tall, near=0.03):
    """Bones that stand where a named one stands, laid into it."""
    gone, into = set(), {}
    for i in range(len(tree.names)):
        if i in said:
            continue
        named = min(said, key=lambda k: np.linalg.norm(tree.places[k] - tree.places[i]))
        if np.linalg.norm(tree.places[named] - tree.places[i]) < near * tall:
            gone.add(i)
            into[i] = named
    # A bone that moves next to nothing goes to what it hangs from.
    mass = tree.weights.sum(0) / max(tree.weights.sum(), 1e-9)
    for i in range(len(tree.names)):
        if i not in said and i not in gone and tree.parents[i] >= 0 and mass[tree.below(i)].sum() < 0.0004:
            gone.add(i)
            into[i] = tree.parents[i]
    for i in gone:
        k = into[i]
        while k in gone:
            k = into[k]
        into[i] = k
    named = {tree.names[i]: n for i, n in said.items()}
    out = tree.without(gone, into)
    return out, {i: named[n] for i, n in enumerate(out.names) if n in named}, len(gone)


def creature(tree, points):
    """Names by place for a body with a head before it: legs, neck, head, tail, wings. {number: name}, and the limbs as chains."""
    P, low, tall = tree.places, points[:, 2].min(), np.ptp(points[:, 2])
    long = np.ptp(points[:, 1])
    ends = tree.ends()
    ground = [e for e in ends if P[e, 2] < low + 0.1 * tall]
    middle = (points[:, 1].min() + points[:, 1].max()) / 2
    limbs, said, taken = {}, {}, set()
    pairs = {}
    for e in ground:
        way = tree.up(e)
        # A leg begins where it leaves the others' way.
        others = {b for o in ends if o != e and np.linalg.norm(P[o] - P[e]) > 0.12 * tall for b in tree.up(o)}
        leg = [b for b in way if b not in others][::-1]
        if len(leg) < 2:
            continue
        side = "left" if P[e, 0] > 0 else "right"
        top = P[leg[0]]
        pairs.setdefault(tuple(leg[:1]), (leg, side, top))
    legs = sorted(pairs.values(), key=lambda v: v[2][1])
    four = len(legs) >= 4
    for leg, side, top in legs:
        name = side + ((" front paw" if top[1] < middle else " hind paw") if four else " foot")
        if name in limbs and len(limbs[name]) >= len(leg):
            continue
        limbs[name] = leg
    for leg in limbs.values():
        taken |= set(leg)
    free = [e for e in ends if not taken & set(tree.up(e))]
    fore = [e for e in free if P[e, 2] > low + 0.4 * tall] or free
    nose = min(fore, key=lambda e: P[e, 1] - 0.3 * P[e, 2])
    trunk_top = max({b for leg in limbs.values() for b in [tree.parents[leg[0]]] if b >= 0}, key=lambda b: -P[b, 1] if four else P[b, 2], default=0)
    way = tree.up(nose)
    root = tree.up(nose)[-1]
    neck = [b for b in way if b not in tree.up(trunk_top)][::-1]
    limbs_of = {"neck and head": neck}
    back = [e for e in free if e != nose and not set(neck) & set(tree.up(e)) and P[e, 1] > middle + 0.25 * long]
    if back:
        tail = tree.up(max(back, key=lambda e: P[e, 1]))
        limbs_of["tail"] = [b for b in tail if b not in way and b not in taken][::-1]
    for name, leg in limbs.items():
        for k, b in enumerate(leg, 1):
            said[b] = f"{name.replace(' paw', '').replace(' foot', '')} leg {k}"
    for k, b in enumerate(neck, 1):
        said[b] = f"neck {k}"
    for k, b in enumerate(limbs_of.get("tail", ()), 1):
        said[b] = f"tail {k}"
    trunk = [b for b in tree.up(neck[0])[1:] if b not in said][::-1] if neck else [root]
    for k, b in enumerate(trunk, 1):
        said[b] = "hips" if k == 1 else f"spine {k - 1}"
    return said, limbs, neck, limbs_of.get("tail", []), trunk


def draft(tree, said, limbs, neck, tail, trunk, name):
    """A card's first draft for a creature: which bones are whose, eyes and places to be read off a plan."""
    n = lambda b: said[b]  # noqa: E731
    mass = tree.weights.sum(0)
    head = max(neck[len(neck) // 2 :], key=lambda b: mass[b]) if neck else trunk[-1]
    turn = neck[: neck.index(head) + 1] if head in neck else [head]
    share = np.linspace(1, 2, len(turn))
    share = share / share.sum()
    rows = [f"# {name}: drafted by names.py from where its bones are. Places are metres: x to its left, y behind it, z up; read them off bones.py's plan.", ""]
    rows += [f'breath = ["{n(trunk[-1])} scale.x .015"]', "", "[body]", f'hips = "{n(trunk[0])}"', f'chest = "{n(trunk[-1])}"']
    if len(turn) > 1:
        rows.append(f'neck = "{n(turn[0])}"')
    rows.append("head = [" + ", ".join(f'["{n(b)}", {s:.2f}]' for b, s in zip(turn, share)) + "]")
    p = tree.places[head]
    rows += ["", "[eyes]                          # these two are guesses beside the head's bone", f'left = ["{n(head)}", {abs(p[0]) + .03:.3f}, {p[1] - .05:.3f}, {p[2] + .05:.3f}]', f'right = ["{n(head)}", {-abs(p[0]) - .03:.3f}, {p[1] - .05:.3f}, {p[2] + .05:.3f}]', "reach = [10, 6, 6]"]
    rows += ["", "[limbs]"]
    low = np.array([tree.places[b, 2] for leg in limbs.values() for b in leg]).min() if limbs else 0
    for limb, leg in limbs.items():
        # The end is the joint over the ground; toes after it lie as they lay.
        end = next((k for k, b in enumerate(leg) if tree.places[b, 2] < low + 0.09 * np.ptp(tree.places[:, 2])), len(leg) - 1)
        chain = leg[: max(end, 1) + 1]
        rows.append(f'"{limb}" = {{ bones = [{", ".join(chr(34) + n(b) + chr(34) for b in chain)}], stands = true{", bends = " + chr(34) + "back" + chr(34) if "front" in limb else ""} }}')
    rows += ["", "[places]", f'nose = ["{n(head)}", {tree.places[neck[-1]][0] if neck else 0:.3f}, {tree.places[neck[-1]][1] if neck else 0:.3f}, {tree.places[neck[-1]][2] if neck else 0:.3f}]']
    if tail:
        rows += ["", "[own]", "wag = [" + ", ".join(f'"{n(b)} turn.z .4"' for b in tail) + "]"]
    return "\n".join(rows) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--creature", action="store_true")
    a = parser.parse_args()
    g = glb.Glb(a.source)
    points, faces, normals, uv = g.mesh()
    turn = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])
    names, parents, places = skeleton(g)
    at = g.json["meshes"][0]["primitives"][0]["attributes"]
    weights = np.zeros((len(points), len(names)))
    np.put_along_axis(weights, g.array(at["JOINTS_0"]).astype(int), g.array(at["WEIGHTS_0"]).astype(float), 1)
    if (weights.sum(1) < 0.99).any():  # a joint named twice by one point
        weights[:] = 0
        for k in range(4):
            np.add.at(weights, (np.arange(len(points)), g.array(at["JOINTS_0"])[:, k].astype(int)), g.array(at["WEIGHTS_0"])[:, k])
    tree, p = Tree(names, parents, places @ turn.T, weights), points @ turn.T
    human = None
    if a.creature:
        said, limbs, neck, tail, trunk = creature(tree, p)
        a.target.with_suffix(".card.toml").write_text(draft(tree, said, limbs, neck, tail, trunk, a.target.stem))
        gone = 0
    else:
        said = person(tree, p)
        tree, said, gone = once(tree, said, np.ptp(p[:, 2]))
        human = {n: i for i, n in said.items()}
    out = [said.get(i, f"loose {i}") for i in range(len(tree.names))]
    glb.write(a.target, points, faces, uv, source=g, normals=normals, name=a.target.stem, human=human, bones={"names": out, "parents": tree.parents, "joints": tree.places @ turn, "weights": tree.weights})
    print(f"{a.target.name}: {len(said)} of {len(out)} bones named" + (f", {gone} that lay on others gone" if gone else "") + "; without a name: " + (", ".join(n for i, n in enumerate(out) if i not in said) or "none"))


if __name__ == "__main__":
    main()
