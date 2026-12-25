"""Finds out which bone is which by where it is, and says so in the file.

    python3 names.py raw.glb out.glb            a person: VRM's names, so that `palladion.figures` writes the whole card
    python3 names.py raw.glb out.glb --creature four legs, two, a tail, a neck: names by place, and a draft of the card beside it (out.card.toml)

A rigger that has learnt from many files gives good places and weights but no names, and now and then a bone twice. The names here come from the
tree and the places alone: feet are the ends that reach the ground on each side, hands the ends that spread into fingers or reach farthest out,
the head is the highest thing that hangs from where the arms do. What lies on a named bone again is laid into it with its weights."""

from __future__ import annotations

import argparse
import tomllib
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


def plain(tree, tall):
    """The same without the helpers a rigger adds: bones that lie on what they hang from, ends that move nothing, and ends that only share out the
    turn of the stretch they lie along. Each one's weights go to the bone that moves that stretch anyway."""
    while True:
        P, mass, into = tree.places, tree.weights.sum(0) / tree.weights.sum(), {}
        for i in range(len(tree.names)):
            p, kids = tree.parents[i], tree.kids(i)
            if p < 0:
                continue
            if np.linalg.norm(P[i] - P[p]) < (0.02 if kids else 0.035) * tall or (not kids and mass[i] < 5e-5):
                into = {i: p}
            elif not kids:
                for b in (b for b in tree.below(p) if b not in (i, p)):
                    u = tree.parents[b]
                    d = P[b] - P[u]
                    if (tree.kids(b) or u != p) and np.linalg.norm(P[i] - P[u] - np.clip((P[i] - P[u]) @ d / (d @ d), 0, 1) * d) < 0.09 * tall:
                        into = {i: u}
                        break
            if into:
                break
        if not into:
            return tree
        tree = tree.without(set(into), into)


def creature(tree, points):
    """Names by place for a body on two or four legs with its head before it. `limbs`: {name: its bones from where it hangs to the ankle}."""
    P, low, tall = tree.places, points[:, 2].min(), np.ptp(points[:, 2])
    ends = tree.ends()
    # Ends near the ground whose ways meet near the ground are the toes of one foot.
    feet = []
    for e in (e for e in ends if P[e, 2] < low + 0.1 * tall or (P[e, 2] < low + 0.2 * tall and tree.weights[:, e].max() > 0 and points[tree.weights[:, e] > 0.5, 2].min(initial=np.inf) < low + 0.02 * tall)):
        for foot in feet:
            if P[(m := tree.meet(foot[0], e)), 2] < low + 0.25 * tall:
                foot[:] = [m, *foot[1:], e]
                break
        else:
            feet.append([e, e])
    ways = {f[0]: tree.up(f[0]) for f in feet}
    free = [e for e in ends if not set(tree.up(e)) & set(ways)]
    fore = [e for e in free if P[e, 2] > low + 0.35 * tall]
    if not fore or not feet:
        raise SystemExit("no bone goes to its head, or none to the ground: take the rig of another seed")
    nose = min(fore, key=lambda e: P[e, 1])
    shared = {}
    for way in [*ways.values(), tree.up(nose)]:
        for b in way:
            shared[b] = shared.get(b, 0) + 1
    legs = []
    for foot, way in ways.items():
        leg = [b for b in way if shared[b] == 1][::-1]
        toes = [[b for b in tree.up(e) if b not in leg and b not in tree.up(foot)][::-1] for f in feet if f[0] == foot for e in f[1:]]
        if len(leg) < 2:
            continue
        ankle = next((k for k, b in enumerate(leg) if P[b, 2] < low + 0.17 * tall), len(leg) - 1)
        legs.append((leg[: ankle + 1], [t for t in [leg[ankle + 1 :], *toes] if t]))
    legs.sort(key=lambda v: P[v[0][0], 1])
    said, limbs = {}, {}
    for pair, (one, end) in enumerate((("front", "paw"), ("hind", "paw")) if len(legs) >= 4 else (("", "foot"),)):
        two = sorted(legs[2 * pair : 2 * pair + 2], key=lambda v: -P[v[0][0], 0])
        for side, (leg, toes) in zip(SIDES, two):
            limbs[" ".join(w for w in (side, one, end) if w)] = leg
            for k, b in enumerate(leg, 1):
                said[b] = " ".join(w for w in (side, one, "leg", str(k)) if w)
            for t, toe in enumerate(toes, 1):
                for k, b in enumerate(toe, 1):
                    said[b] = " ".join(w for w in (side, one, "toe" if len(toes) > 1 else "toes", str(t) if len(toes) > 1 else "", str(k)) if w)
    trunk = [b for b in tree.up(nose) if shared[b] > 1][::-1]
    neck = [b for b in tree.up(nose) if shared[b] == 1][::-1]
    # The head is where ears hang; without ears, where the neck has come to its top and turns forward.
    ears = [b for b in neck if len(tree.kids(b)) > 1]
    head = ears[-1] if ears else next(b for b in neck if P[b, 2] > P[neck, 2].max() - 0.03 * tall)
    for k, b in enumerate(neck[: neck.index(head)], 1):
        said[b] = f"neck {k}"
    said[head] = "head"
    for k, b in enumerate(neck[neck.index(head) + 1 :], 1):
        said[b] = f"snout {k}"
    middle = np.mean([P[k, 0] for k in tree.kids(head) if k not in said] or [0])
    for e in ends:
        way = [b for b in tree.up(e) if b not in said and b not in trunk][::-1]
        if not way:
            continue
        if head in tree.up(e):
            what = ("left" if P[way[0], 0] > middle else "right") + " ear"
        elif P[way[-1], 1] > P[trunk[0], 1]:
            what = "tail"
        else:
            continue
        for k, b in enumerate(way, 1):
            said.setdefault(b, f"{what} {k}")
    for k, b in enumerate(trunk):
        said[b] = "hips" if k == 0 else f"spine {k}"
    return said, limbs, neck[: neck.index(head) + 1], sorted((b for b, n in said.items() if n.startswith("tail")), key=lambda b: said[b]), trunk


def draft(tree, said, limbs, neck, tail, trunk, name):
    """A card's first draft for a creature: which bones are whose; eyes and places are to be read off a plan."""
    n = lambda b: f'"{said[b]}"'  # noqa: E731
    P = tree.places

    def row(bones, shares):
        shares = np.asarray(shares, float) / np.sum(shares)
        return "[" + ", ".join(f"[{n(b)}, {s:.2f}]" for b, s in zip(bones, shares)) + "]"

    head = neck[-1]
    rows = [f"# {name}: drafted by names.py from where its bones are. Metres: x to its left, y behind it, z up; read places off bones.py's plan.", ""]
    rows += [f"breath = [\"{said[trunk[-1]]} scale.x .015\"]", "", "[body]", f"hips = {n(trunk[0])}"]
    if len(trunk) > 1:
        rows.append(f"chest = {row(trunk[1:], np.ones(len(trunk) - 1))}")
    if len(neck) > 2:
        rows.append(f"neck = {row(neck[:2], (1, 1))}")
    rows.append(f"head = {row(neck, np.linspace(1, 2.5, len(neck)))}")
    p = P[head]
    rows += ["", "[eyes]  # guesses beside the head's bone"]
    rows += [f"{s} = [{n(head)}, {p[0] + d:.3f}, {p[1] - 0.05:.3f}, {p[2] + 0.03:.3f}]" for s, d in (("left", 0.03), ("right", -0.03))] + ["reach = [10, 6, 6]", "", "[limbs]"]
    for limb, leg in limbs.items():
        p = P[leg]
        d = (p[-1] - p[0]) / np.linalg.norm(p[-1] - p[0])
        off = p - p[0] - ((p - p[0]) @ d)[:, None] * d
        bend = off[int(np.linalg.norm(off, axis=1).argmax())]
        way = "back" if "front" in limb else "forward" if "hind" in limb else "forward" if bend[1] < 0 else "back"
        rows.append(f'"{limb}" = {{ bones = [{", ".join(map(n, leg))}], stands = true, bends = "{way}" }}')
    if tail:
        rows += ["", "[own]", "wag = [" + ", ".join(f'"{said[b]} turn.z .4"' for b in tail) + "]"]
    return "\n".join(rows) + "\n"


def tidy(weights, parents, points, faces, least=0.25, soft=0.0):
    """Takes away what a bone moves far from the rest of what it moves (a beak's tip that goes with a toe): of the pieces of the surface that a bone
    has a hand in, those that do not adjoin what the bone above it moves and those with less than `least` of the largest one's weight. Points left with next to nothing take their neighbours' weights.
    `soft`: metres over which one bone's hold passes into the next one's: a thick limb folds hard without."""
    from scipy.sparse import coo_matrix, diags
    from scipy.sparse.csgraph import connected_components
    from scipy.spatial import cKDTree

    first, one = np.unique(np.round(points * 1e5).astype(np.int64), axis=0, return_index=True, return_inverse=True)[1:]
    one = one.ravel()
    w, f, count = weights[first].copy(), one[faces], len(first)
    a, b = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]).T
    near = coo_matrix((np.ones(2 * len(a)), (np.r_[a, b], np.r_[b, a])), (count, count)).tocsr()
    lost, held = 0, {}
    depth = lambda k: 0 if parents[k] < 0 else 1 + depth(parents[k])  # noqa: E731
    for k in sorted(range(w.shape[1]), key=depth):
        p = parents[k]
        while p >= 0 and not held[p].any():
            p = parents[p]
        on = np.flatnonzero(w[:, k] > 0.01)
        held[k] = np.zeros(count, bool)
        if len(on) < 2:
            continue
        number, piece = connected_components(near[on][:, on], directed=False)
        much = np.bincount(piece, w[on, k])
        if p >= 0:
            beside = held[p].copy()
            for _ in range(2):
                beside |= near @ beside > 0
            touches = np.bincount(piece, beside[on]) > 0
            much = much * touches
        off = on[much[piece] <= least * much.max()]
        w[off, k] = 0
        held[k][on] = True
        held[k][off] = False
        lost += len(off)
    known = w.sum(1) > 0.35
    w[~known] = 0
    w[known] /= w[known].sum(1, keepdims=True)
    for _ in range(200):
        if known.all():
            break
        more = near[~known] @ w
        found = more.sum(1) > 0
        if not found.any():
            break
        at = np.flatnonzero(~known)[found]
        w[at] = more[found] / more[found].sum(1, keepdims=True)
        known[at] = True
    if not known.all():  # crumbs of surface that hang on nothing
        w[~known] = w[known][cKDTree(points[first][known]).query(points[first][~known])[1]]
    if soft:
        long = np.linalg.norm(points[first][a] - points[first][b], axis=1).mean()
        near = diags(1 / np.maximum(np.asarray((near > 0).sum(1)).ravel(), 1)) @ (near > 0)
        for _ in range(round(2 * (soft / long) ** 2)):
            w = 0.5 * w + 0.5 * (near @ w)
    return w[one], lost


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--creature", action="store_true")
    parser.add_argument("--soft", type=float, default=0.0, help="metres over which one bone's hold passes into the next one's; .04 for a bear, nothing for thin legs")
    parser.add_argument("--glass", help="eyes of glass over painted ones, from a TOML: [[ball]] at = [x, y, z], radius, color = [r, g, b], bone")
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
        many = len(tree.names)
        tree = plain(tree, np.ptp(p[:, 2]))
        said, limbs, neck, tail, trunk = creature(tree, p)
        a.target.with_suffix(".card.toml").write_text(draft(tree, said, limbs, neck, tail, trunk, a.target.stem))
        gone = many - len(tree.names)
    else:
        said = person(tree, p)
        tree, said, gone = once(tree, said, np.ptp(p[:, 2]))
        human = {n: i for i, n in said.items()}
    tree.weights, lost = tidy(tree.weights, tree.parents, p, faces, soft=a.soft)
    out = [said.get(i, f"loose {i}") for i in range(len(tree.names))]
    round_, corners = glb.ball()
    glass = tomllib.loads(Path(a.glass).read_text())["ball"] if a.glass else ()
    more = [{"name": f"glass {k}", "bone": b["bone"], "points": np.array(b["at"]) @ turn + b["radius"] * round_, "faces": corners, "normals": round_, "color": b["color"]} for k, b in enumerate(glass)]
    glb.write(a.target, points, faces, uv, more=more, source=g, normals=normals, name=a.target.stem, human=human, bones={"names": out, "parents": tree.parents, "joints": tree.places @ turn, "weights": tree.weights})
    print(f"{a.target.name}: {lost} points taken from bones that are elsewhere; {len(said)} of {len(out)} bones named" + (f", {gone} that lay on others gone" if gone else "") + "; without a name: " + (", ".join(n for i, n in enumerate(out) if i not in said) or "none"))


if __name__ == "__main__":
    main()
