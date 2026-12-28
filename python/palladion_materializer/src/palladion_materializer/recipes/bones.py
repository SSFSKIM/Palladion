"""Which bone is which, by where it is.

A rigger that has learnt from many files gives good places and weights, but no names, and now and then a bone twice. The names
come from the tree and the places alone: feet are the ends that reach the ground on each side, hands the ends that spread into
fingers or reach farthest out, the head is where the way ends that goes highest or foremost. Which bone the file has at the
root says nothing: it is hung up by its hips first. What has no name in the end is laid, with its weights, into what it goes with.
All places are the engine's: x to its left, y behind it, z up."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Iterable, Mapping, Sequence

import numpy as np

from .. import bodies

SIDES = (("left", 1.0), ("right", -1.0))
MOST = 600  # bones that are looked at: what a rigger gives has fifty


class NotFound(Exception):
    """What of a body wasn't there to be named."""


@dataclass
class Named:
    names: list[str]
    parents: list[int]
    places: np.ndarray
    weights: np.ndarray


class Tree:
    """Bones with their places, how much of each point each moves, and the points."""

    def __init__(self, parents: Sequence[int], places, weights, points):
        self.parents, self.places, self.weights, self.points = list(parents), np.asarray(places, float), np.array(weights, float), points
        if len(self.parents) > MOST:
            raise NotFound(f"there are {len(self.parents)} of them")
        if not np.isfinite(self.places).all():
            raise NotFound("one of them is nowhere")
        used = points[self.weights.sum(1) > 0] if len(points) else points
        self.low, self.high = used.min(0), used.max(0)
        self.tall = float(self.high[2] - self.low[2]) or 1.0
        self.size = float((self.high - self.low).max()) or 1.0

    # -- the tree ----------------------------------------------------------------------------
    def kids(self, i: int) -> list[int]:
        return [c for c, p in enumerate(self.parents) if p == i]

    def up(self, i: int) -> list[int]:
        """From a bone to its root, itself first."""
        out = [i]
        while self.parents[out[-1]] >= 0:
            out.append(self.parents[out[-1]])
        return out

    def below(self, i: int) -> list[int]:
        out = [i]
        for b in out:
            out += self.kids(b)
        return out

    def path(self, top: int, end: int) -> list[int]:
        """The bones under ``top`` on the way to ``end``, which is last."""
        way = self.up(end)
        return way[: way.index(top)][::-1]

    def way(self, a: int, b: int) -> list[int]:
        """From one to the other, whatever hangs from what."""
        one, other = self.up(a), self.up(b)
        meets = next((i for i in one if i in set(other)), None)
        if meets is None:
            raise NotFound("they are several trees that nothing joins")
        return [*one[: one.index(meets) + 1], *other[: other.index(meets)][::-1]]

    def between(self, a: int, b: int, c: int) -> int:
        """Where the ways of three part."""
        return next(i for i in self.way(a, b) if i in set(self.way(a, c)) & set(self.way(b, c)))

    def ends(self) -> list[int]:
        """The outermost bones, the root too where one thing hangs from it."""
        has = [0] * len(self.parents)
        for i, p in enumerate(self.parents):
            if p >= 0:
                has[p] += 1
                has[i] += 1
        return [i for i, n in enumerate(has) if n <= 1]

    # -- changes -----------------------------------------------------------------------------
    def joined(self) -> "Tree":
        """Several roots as one tree: each hangs from the bone nearest to it of the tree that moves most."""
        roots = [i for i, p in enumerate(self.parents) if p < 0]
        mass = self.weights.sum(0)
        if len(roots) < 2:  # and one that only carries another, a point on the ground, goes
            kids = self.kids(roots[0])
            return self.without({roots[0]: kids[0]})[0].joined() if len(kids) == 1 and mass[roots[0]] < 5e-5 * mass.sum() else self
        roots.sort(key=lambda r: -mass[self.below(r)].sum())
        parents = list(self.parents)
        whole = self.below(roots[0])
        for r in roots[1:]:
            its = self.below(r)
            parents[r] = min(whole, key=lambda i: np.linalg.norm(self.places[i] - self.places[r]))
            whole = whole + its
        return Tree(parents, self.places, self.weights, self.points).joined()

    def hung_by(self, i: int) -> "Tree":
        """The same with another bone at the root. A bone moves the stretch that begins at it; between the old root and the new one that stretch
        now begins at its other end, so what a bone moves there goes on turning about where it joins the new root's side."""
        way = self.up(i)
        parents, places = list(self.parents), self.places.copy()
        for below, above in zip(way, way[1:]):
            parents[above] = below
            places[above] = self.places[below]
        parents[i] = -1
        return Tree(parents, places, self.weights, self.points)

    def without(self, into: Mapping[int, int]) -> tuple["Tree", dict[int, int]]:
        """The same without some bones, each laid with its weights ``into`` another; and the new numbers of those that stay."""
        into = dict(into)
        for i in into:
            k, seen = into[i], {i}
            while k in into and k not in seen:
                seen.add(k)
                k = into[k]
            into[i] = k
        weights = self.weights.copy()
        for i, k in into.items():
            weights[:, k] += weights[:, i]
        keep = [i for i in range(len(self.parents)) if i not in into]
        number = {i: k for k, i in enumerate(keep)}

        def above(i: int) -> int:
            p = self.parents[i]
            if p in into and i not in self.up(into[p]):  # what hung from it hangs from who took its place
                p = into[p]
            while p in into:
                p = self.parents[p]
            return -1 if p == i else p

        parents = [number.get(above(i), -1) for i in keep]
        return Tree(parents, self.places[keep], weights[:, keep], self.points), number

    def plain(self) -> "Tree":
        """The same without the helpers that a rigger adds: bones that lie on what they hang from, ends that move nothing, and ends that only
        share out the turn of the stretch they lie along."""
        tree = self
        while True:
            P, tall = tree.places, tree.tall
            mass, into = tree.weights.sum(0) / max(tree.weights.sum(), 1e-9), {}
            for i, p in enumerate(tree.parents):
                if p < 0:
                    continue
                kids = tree.kids(i)
                if np.linalg.norm(P[i] - P[p]) < (0.02 if kids else 0.035) * tall or (not kids and mass[i] < 5e-5):
                    into = {i: p}
                elif not kids:
                    for b in (b for b in tree.below(p) if b not in (i, p)):
                        u = tree.parents[b]
                        d = P[b] - P[u]
                        if (tree.kids(b) or u != p) and np.linalg.norm(P[i] - P[u] - np.clip((P[i] - P[u]) @ d / max(d @ d, 1e-12), 0, 1) * d) < 0.09 * tall:
                            into = {i: u}
                            break
                if into:
                    break
            if not into:
                return tree
            tree, _ = tree.without(into)

    def named(self, said: Mapping[int, str], order: Iterable[str]) -> Named:
        """What has a name, everything else laid into it: what stands where a named one stands into that, else into what it hangs from."""
        P, into = self.places, {}
        root = next(i for i, n in said.items() if n == "hips")
        for i in range(len(self.parents)):
            if i in said:
                continue
            near = min(said, key=lambda k: np.linalg.norm(P[k] - P[i]))
            kids = [k for k in said if self.parents[k] == i]
            above = next((k for k in self.up(i)[1:] if k in said), root)
            into[i] = near if np.linalg.norm(P[near] - P[i]) < 0.02 * self.size and (near in kids or near in self.up(i)) else above
        tree, number = self.without(into)
        names = {number[i]: n for i, n in said.items()}
        order = [n for n in order if n in said.values()]
        at = [next(i for i, m in names.items() if m == n) for n in order]
        new = {i: k for k, i in enumerate(at)}
        return Named(order, [new.get(tree.parents[i], -1) for i in at], tree.places[at], tree.weights[:, at])


# -- which way it looks ----------------------------------------------------------------------------------------
def facing(tree: Tree, body: str, called: Mapping[str, int], told: float, wings: int = 0, *, lands: bool = True) -> float | None:
    """By how many degrees to its left a body stands turned from its front, by its bones: its legs hang two and two, and its trunk goes from its hips
    to where the front ones do, whatever its neck, a wing or its tail does. It is named as it would stand turned by every 30 degrees, and
    where that can be done its own bones say what is left. Which of its two ends is the front say its feet, which reach further ahead, its head,
    which it bears higher than its tail, and what was ``told``, to that side or the other. None where the bones can't say."""
    some = np.random.default_rng(0).permutation(len(tree.points))[:6000]
    tree, best = Tree(tree.parents, tree.places, tree.weights[some], tree.points[some]), {}
    for by in np.arange(12) * 30.0 + told:
        for _ in range(4):
            back = _about_up(-by)
            here = Tree(tree.parents, tree.places @ back.T, tree.weights, tree.points @ back.T)
            try:
                its = person(here, called) if body in bodies.HUMAN_BODIES else creature(here, body, wings, lands=lands)
            except (NotFound, StopIteration, ValueError, IndexError):
                break
            ahead, agree = _ahead(its)
            off = float(np.degrees(np.arctan2(ahead[0], -ahead[1])))
            by = (by + off + 180) % 360 - 180
            if abs(off) < 1:
                far = min(abs((by - t + 180) % 360 - 180) + more for t, more in ((told, 0), (-told, 30)))
                best[round(by)] = 1 - agree - _tread(its, here.points) - _borne(its, here.tall) + far / 360 + abs(by) / 3600, by
                break
    return min(best.values())[1] if best else None


def _about_up(degrees: float) -> np.ndarray:
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def _ahead(its: Named) -> tuple[np.ndarray, float]:
    """Which way a named body looks, on the ground, and how far its bones agree on it, 1 at most."""
    at, ways = dict(zip(its.names, its.places[:, :2])), []
    for of in ("UpperLeg", "UpperArm", " leg 1", " front leg 1", " hind leg 1", " fin 1", " wing 2"):
        if {"left" + of, "right" + of} <= set(at):
            x, y = at["left" + of] - at["right" + of]
            ways.append((y, -x))
    if (back := bodies.row(at, "spine")) and not any("leg" in n for n in at):  # what has no legs is as long as it is
        ways.append(at["head"] - at["hips"])
    elif back:
        ways.append(at[back[-1]] - at["hips"])
    if tail := bodies.row(at, "tail") if not any("leg" in n.lower() for n in at) else ():
        ways.append(at["hips"] - at[tail[-1]])
    ways = np.array(ways)
    whole = ways.sum(0)
    return whole, float(np.linalg.norm(whole) / max(np.linalg.norm(ways, axis=1).sum(), 1e-12))


def _tread(its: Named, points: np.ndarray) -> float:
    """How much further its feet reach ahead of their ankles than behind them, as a share of their length; 0 where that is little."""
    out = []
    for i, n in enumerate(its.names):
        side = n.split(" ")[0]
        if n.endswith("Foot") or " leg " in n and n == bodies.row(dict.fromkeys(its.names), n.rsplit(" ", 1)[0])[-1]:
            toes = [k for k, m in enumerate(its.names) if m == n.replace("Foot", "Toes") or m.startswith(n.rsplit(" ", 1)[0].replace("leg", "toes") + " ") and side in m]
            foot = points[(its.weights[:, sorted({i, *toes})].sum(1) > 0.5) & (points[:, 2] < its.places[i, 2])][:, 1] - its.places[i, 1]
            if len(foot) > 3 and np.ptp(foot) > 0:
                out.append(-(foot.min() + foot.max()) / np.ptp(foot))
    much = float(np.mean(out)) if out else 0.0
    return much if abs(much) > 0.2 else 0.0


def _borne(its: Named, tall: float) -> float:
    at = dict(zip(its.names, its.places[:, 2]))
    tail = bodies.row(at, "tail") if any("leg" in n for n in at) else []
    return 0.3 * float(np.sign(at["head"] - at[tail[-1]])) if tail and abs(at["head"] - at[tail[-1]]) > 0.1 * tall else 0.0


# -- a person ------------------------------------------------------------------------------------------------
FINGERS = ("Index", "Middle", "Ring", "Little")


def person(tree: Tree, called: Mapping[str, int]) -> Named:
    """VRM's names. ``called``: those that the file says itself, which hold where they stand as a person's do."""
    said = {i: n for n, i in called.items() if n in bodies.HUMAN}
    if len(said) == len(called) and set(bodies.NEEDED) <= set(called) and _why_not(tree, said) is None:
        for s, _ in SIDES:  # a rigger that was taught the names has the large bones right, and may take a finger for a thumb
            theirs, ours = {i: n for i, n in said.items() if n.startswith(tuple(s + f for f in ("Thumb", *FINGERS)))}, {}
            sure = _fingers(tree, called[s + "Hand"], s, ours)
            thumb = {i for i, n in ours.items() if "Thumb" in n}
            if not theirs or sure > 0.1 and not thumb & {i for i, n in theirs.items() if "Thumb" in n}:
                said = {i: n for i, n in said.items() if i not in theirs} | ours
        return _human(tree, said)
    tree, said = _by_place(tree.joined())
    if why := _why_not(tree, said):
        raise NotFound(why)
    return _human(tree, said)


def _human(tree: Tree, said: dict[int, str]) -> Named:
    its = tree.named(said, bodies.HUMAN)
    mass = dict(zip(its.names, its.weights.sum(0) / max(its.weights.sum(), 1e-9)))
    if still := [n for n in ("head", "leftUpperLeg", "rightUpperLeg", "leftLowerLeg", "rightLowerLeg", "leftUpperArm", "rightUpperArm") if mass[n] < 1e-4]:
        raise NotFound(f"no skin goes with its {still[0]}")
    return its


def _why_not(tree: Tree, said: Mapping[int, str]) -> str | None:
    at = {n: tree.places[i] for i, n in said.items()}
    if missing := [n for n in bodies.NEEDED if n not in at]:
        return f"there is no {', no '.join(missing[:4])}"
    for b in ("UpperArm", "LowerArm", "Hand", "UpperLeg", "LowerLeg", "Foot"):
        if at["left" + b][0] <= at["right" + b][0]:
            return f"its left {b} lies to the right of its right one"
    if not at["head"][2] > at["hips"][2] > max(at["leftFoot"][2], at["rightFoot"][2]):
        return "its head isn't above its hips, or its hips aren't above its feet"
    for s, _ in SIDES:
        if not at[s + "UpperLeg"][2] > at[s + "LowerLeg"][2] > at[s + "Foot"][2]:
            return f"its {s} leg has no knee between hip and foot"
        if np.linalg.norm(at[s + "Hand"] - at[s + "UpperArm"]) < 0.12 * tree.tall:
            return f"its {s} arm is too short to be one"
    return None


def _by_place(tree: Tree) -> tuple[Tree, dict[int, str]]:
    P, low, tall = tree.places, tree.low[2], tree.tall
    ends, feet = tree.ends(), {}
    x0 = float(np.median(P[:, 0]))
    for s, sign in SIDES:
        near = [e for e in ends if sign * (P[e, 0] - x0) > 0.01 * tall and P[e, 2] < low + 0.12 * tall]
        if not near:
            raise NotFound(f"none reaches the ground on its {s}")
        feet[s] = max(near, key=lambda e: (len(tree.up(e)), -P[e, 2]))
    top = max(ends, key=lambda e: P[e, 2])
    hips = tree.between(feet["left"], feet["right"], top)
    if hips in feet.values() or hips == top:
        raise NotFound("its legs meet nowhere")
    tree = tree.hung_by(hips)
    P, ends, said = tree.places, tree.ends(), {}
    for s, _ in SIDES:
        way = [i for i in tree.path(hips, feet[s]) if P[i, 2] < P[hips, 2] + 0.05 * tall]
        ankle = next((k for k, i in enumerate(way) if P[i, 2] < low + 0.13 * tall), len(way) - 1)
        if ankle < 1:
            raise NotFound(f"its {s} leg is one bone")
        said |= {way[0]: s + "UpperLeg", way[ankle]: s + "Foot"}
        if between := way[1:ankle]:
            half = (P[way[0], 2] + P[way[ankle], 2]) / 2
            said[min(between, key=lambda i: abs(P[i, 2] - half))] = s + "LowerLeg"
        if ankle + 1 < len(way):
            said[way[ankle + 1]] = s + "Toes"
    legs = {i for s in feet.values() for i in tree.path(hips, s)}
    hands = {}
    for s, sign in SIDES:
        far = [i for i in range(len(P)) if i not in legs and i != hips and sign * (P[i, 0] - x0) > 0.08 * tall]
        if not far:
            raise NotFound(f"none reaches out to its {s}")
        spread = [i for i in far if sum(1 for c in tree.kids(i) if tree.kids(c)) >= 2]
        out = lambda i, sign=sign: sign * P[i, 0]  # noqa: E731
        hands[s] = max(spread, key=out) if spread else max((i for i in far if not tree.kids(i)), key=out)
    chest = tree.between(hands["left"], hands["right"], hips)
    if chest == hips or chest in hands.values():
        raise NotFound("its arms hang from its hips: no chest between them")
    for s, sign in SIDES:
        way = tree.path(chest, hands[s])
        if not any(tree.kids(c) for c in tree.kids(way[-1])) and len(way) > 3:  # no fingers to say where the hand begins
            tip = tree.points[int((sign * tree.points[:, 0]).argmax())]
            way = way[: 1 + min(range(2, len(way)), key=lambda k: abs(np.linalg.norm(tip - P[way[k]]) - 0.105 * tall))]
        hand, arm = way[-1], way[:-1]
        said[hand] = s + "Hand"
        if len(arm) >= 3:
            said[arm[0]] = s + "Shoulder"
            arm = arm[1:]
        if len(arm) < 2:
            raise NotFound(f"its {s} arm has no elbow")
        said[arm[0]] = s + "UpperArm"
        half = (P[arm[0]] + P[hand]) / 2
        said[min(arm[1:], key=lambda i: np.linalg.norm(P[i] - half))] = s + "LowerArm"
        _fingers(tree, hand, s, said)
    arms = {b for s in hands.values() for b in tree.below(tree.path(chest, s)[0])}
    tops = [e for e in ends if chest in tree.up(e) and e not in arms and e != chest]
    if not tops:
        raise NotFound("nothing goes up from between its arms: no head")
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
    return tree, said


def _fingers(tree: Tree, hand: int, side: str, said: dict[int, str]) -> float:
    """Names them, and says by how much its thumb is more of one than the next finger is."""
    P, chains = tree.places, []
    for c in tree.kids(hand):
        chain = [c]
        while kids := tree.kids(chain[-1]):
            chain.append(max(kids, key=lambda i: len(tree.below(i))))
        if len(chain) >= 2:
            chains.append(chain)
    if len(chains) < 3:
        return 0.0
    # The thumb goes another way than the rest, and begins nearer to the wrist.
    ways = np.array([P[c[-1]] - P[c[0]] for c in chains])
    ways /= np.maximum(np.linalg.norm(ways, axis=1, keepdims=True), 1e-12)
    odd = np.array([1 - float(np.median(ways @ w)) for w in ways])
    near = np.array([np.linalg.norm(P[c[0]] - P[hand]) for c in chains])
    much = odd - 0.4 * near / max(near.max(), 1e-12)
    thumb = int(np.argmax(much))
    # In turn from it by how far their ends are aside: where they begin in the palm, a rigger is often wrong.
    along = np.delete(ways, thumb, 0).mean(0)
    along /= max(np.linalg.norm(along), 1e-12)
    rest = sorted((c for i, c in enumerate(chains) if i != thumb), key=lambda c: np.linalg.norm(np.cross(P[c[-1]] - P[chains[thumb][-1]], along)))[:4]
    # The two outermost say how a hand lies, so of a hand of fewer fingers the last is the little one.
    for name, chain in [("Thumb", chains[thumb]), *zip([*FINGERS[: len(rest) - 1], FINGERS[-1]], rest)]:
        parts = ("Metacarpal", "Proximal", "Distal") if name == "Thumb" else ("Proximal", "Intermediate", "Distal")
        chain = chain if len(chain) <= 3 else chain[1:4] if len(chain) > 4 or name != "Thumb" and np.linalg.norm(P[chain[0]] - P[hand]) < 0.35 * np.linalg.norm(P[chain[1]] - P[hand]) else chain[:3]
        for part, bone in zip(parts, chain):
            said[bone] = side + name + part
    return float(much[thumb] - np.delete(much, thumb).max())


# -- creatures ------------------------------------------------------------------------------------------------
def creature(tree: Tree, body: str, wings: int = 0, *, lands: bool = True) -> Named:
    """The names of ``bodies``, by place. Of wings, as many bones as the rigger gave each (``wings.py`` lays them down anew)."""
    tree = tree.joined().plain()
    if wings and not lands:
        tree, said = _aloft(tree, body)
    else:
        tree, said = _long(tree, body) if body in ("fish", "snake") else _on_legs(tree, body, wings)
    order = sorted(said.items(), key=lambda e: (e[1] != "hips", _kind(e[1])))
    return tree.named(said, [n for _, n in order])


_KINDS = ("hips", "spine", "neck", "head", "snout", "ear", "tail", "front leg", "front toes", "hind leg", "hind toes", "leg", "toes", "fin", "wing")


def _kind(name: str) -> tuple:
    parts = name.split(" ")
    count = int(parts[-1]) if parts[-1].isdigit() else 0
    side = parts[0] if parts[0] in ("left", "right") else ""
    what = " ".join(p for p in parts if p not in ("left", "right") and not p.isdigit())
    return _KINDS.index(what) if what in _KINDS else 99, side, count


def _foremost(tree: Tree, among: list[int]) -> int:
    return min(among, key=lambda e: tree.places[e, 1])


def _aloft(tree: Tree, body: str) -> tuple[Tree, dict[int, str]]:
    """The cross of the wings and the trunk, without relying on a foot or even a tail. A folded leg, however
    much of it got bones, has no name: its whole branch goes into what carries it, with its skin."""
    P, ends = tree.places, tree.ends()
    # Where the path between the widest ends crosses the middle, even on a tree rooted out in a wing.
    across = tree.way(min(ends, key=lambda e: P[e, 0]), max(ends, key=lambda e: P[e, 0]))
    middle = (tree.low[0] + tree.high[0]) / 2
    centre = min(across, key=lambda b: abs(P[b, 0] - middle))
    tips = _tips(tree, ends, centre)
    other = [e for e in ends if e not in tips and not any(_beside(tree, e, t, centre) for t in tips)]
    if not other:
        raise NotFound("nothing goes on from its wings to a head")
    nose = _foremost(tree, other)
    shoulder = tree.between(*tips, nose)
    # The breast may carry a separate girdle. Follow the back from the neck to the rump: where the hind
    # legs branch off if present, else the first bone behind the shoulders. What runs on from there is tail.
    back = max([shoulder, *other], key=lambda e: P[e, 1])
    chest = tree.between(nose, shoulder, back)
    if chest == nose or P[nose, 1] >= P[chest, 1]:
        raise NotFound("no head clear ahead of its wings")
    behind = tree.way(chest, back)[1:]
    hips = next((b for b in behind if len(tree.kids(b)) + (tree.parents[b] >= 0) >= 3), behind[0] if behind else chest)
    tree, inner = _from_hips(tree, hips, nose, tips, [])
    trunk, neck = tree.path(hips, chest), tree.path(chest, nose)
    return _named_trunk(tree, body, {hips: "hips"}, trunk, neck, set(), inner, tips)


def _from_hips(tree: Tree, hips: int, nose: int, tips: Sequence[int], feet: list[list[int]]) -> tuple[Tree, set[int]]:
    root, P = tree.parents.index(-1), tree.places
    tree = tree.hung_by(hips)
    if not tips:
        return tree, set()
    neck = tree.path(hips, nose)
    if tree.parents[root] in (hips, *neck) and any(root in tree.up(e) for e in tips):
        tree.places[root] = P[root]  # a wing's own first bone begins at the shoulder still
    inner = _inner(tree, neck, tips, root)
    return _hung_on(tree, neck, inner, tips, feet), inner


def _on_legs(tree: Tree, body: str, wings: int = 0) -> tuple[Tree, dict[int, str]]:
    P, low, tall = tree.places, tree.low[2], tree.tall
    pairs = 2 if body == "four-legged" else 1

    def touches(e: int) -> bool:
        if P[e, 2] < low + 0.1 * tall:
            return True
        its = tree.weights[:, e] > 0.5
        return bool(P[e, 2] < low + 0.2 * tall and its.any() and tree.points[its, 2].min() < low + 0.02 * tall)

    # Ends that the way between them goes along the ground are the toes of one foot.
    feet: list[list[int]] = []
    for e in (e for e in tree.ends() if touches(e)):
        for foot in feet:
            if P[tree.way(foot[0], e), 2].max() < low + 0.25 * tall:
                foot.append(e)
                break
        else:
            feet.append([e])
    if len(feet) < 2 * pairs:
        raise NotFound(f"the skeleton reaches only {len(feet)} {'foot' if len(feet) == 1 else 'feet'}; this body stands on {2 * pairs}")
    two = _two_and_two(P, feet, pairs, tree)
    others = [e for e in tree.ends() if not any(e in f for pair in two for f in pair)]
    if wings:  # a tail that is seen from the side reaches out as far as they do, but hangs
        hips_at = P[tree.way(two[0][0][0], two[0][1][0]), 2].max()
        tips = _tips(tree, [e for e in others if P[e, 2] > hips_at], two[-1][0][0])
    else:
        tips = ()
    if wings:
        others = [e for e in others if e not in tips and not any(_beside(tree, e, t, two[-1][0][0]) for t in tips)]
    nose = _foremost(tree, others) if others else -1
    if nose < 0 or P[nose, 1] > np.mean([P[f[0], 1] for f in two[-1]]) + 0.05 * tree.size:
        raise NotFound("none goes on to its head")
    hips = tree.between(two[0][0][0], two[0][1][0], nose)
    if any(hips in f for pair in two for f in pair) or hips == nose:
        raise NotFound("its hind legs meet nowhere")
    if pairs == 2 and all(tree.between(two[1][k][0], hips, nose) == hips for k in range(2)):
        raise NotFound("all four legs hang from one bone: no back between them")
    tree, inner = _from_hips(tree, hips, nose, tips, [f for pair in two for f in pair])
    P = tree.places
    said = {hips: "hips"}
    legs = set()
    for (one, foot_of), pair in zip((("hind ", "hind "), ("front ", "front ")) if pairs == 2 else (("", ""),), two):
        joins = tree.between(pair[0][0], pair[1][0], hips) if one == "front " else hips
        for (side, _), foot in zip(SIDES, pair):
            above = joins if joins in tree.up(foot[0]) else next(i for i in tree.up(foot[0]) if i in tree.up(nose))
            ways = [tree.path(above, e) for e in foot]
            common = [b for b in ways[0] if all(b in w for w in ways)]
            leg = [b for b in common if b not in tree.up(nose)]
            ankle = next((k for k, b in enumerate(leg) if P[b, 2] < low + 0.17 * tall), len(leg) - 1)
            leg, on = leg[: ankle + 1], leg[ankle + 1:]
            if len(leg) < 2:
                raise NotFound(f"its {side} {one}leg is one bone")
            legs |= set(leg) | {b for w in ways for b in w if b not in tree.up(nose)}
            for k, b in enumerate(leg, 1):
                said[b] = f"{side} {one}leg {k}"
            toes = [t for w in ways if (t := [*on, *(b for b in w if b not in common)])]
            if toes:  # one row of them is what a foot rolls off on; the rest go along
                far = max(toes, key=lambda t: float(np.linalg.norm(P[t[-1]] - P[leg[-1]])) - 2 * abs(float(P[t[-1], 0] - P[leg[-1], 0])))
                for k, b in enumerate(far, 1):
                    said[b] = f"{side} {foot_of}toes {k}"
    # The trunk goes to where the front legs hang, or for one on two legs to where its neck rises out of it.
    way = tree.path(hips, nose)
    if pairs == 2:
        hangs = [max((way.index(i) for i in tree.up(f[0]) if i in way), default=-1) for f in two[1]]
        last = max(hangs)
        trunk, neck = way[: last + 1], way[last + 1:]
        if not trunk:
            raise NotFound("all four legs hang from one bone: no back between them")
    else:
        rises = next((k for k, b in enumerate(way) if k + 1 < len(way) and _steep(P[way[k + 1]] - P[b])), min(1, len(way) - 1))
        trunk, neck = way[: max(rises, 1) if len(way) > 2 else 0], way[max(rises, 1) if len(way) > 2 else 0:]
    return _named_trunk(tree, body, said, trunk, neck, legs, inner, tips)


def _named_trunk(tree: Tree, body: str, said: dict[int, str], trunk: list[int], neck: list[int], legs: set[int], inner: set[int], tips: Sequence[int]) -> tuple[Tree, dict[int, str]]:
    P, tall, hips, aloft = tree.places, tree.tall, tree.parents.index(-1), not legs
    if not neck:
        raise NotFound("nothing goes on from its back to a head")
    # The head is where ears hang; without ears, where the neck has come to its top and turns forward.
    ears_at = [b for b in neck if sum(1 for c in tree.kids(b) if c not in neck) >= 1 and P[b, 2] > P[neck, 2].max() - 0.12 * tall]
    # A level neck may end in a fork too: the bill and the crown. Turn them together, not just the foremost tip.
    head = ears_at[-1] if ears_at and (body == "four-legged" or not legs) else next(b for b in neck if P[b, 2] > P[neck, 2].max() - 0.03 * tall)
    if head == neck[-1] and len(neck) > 1 and tree.weights[:, head].sum() < 0.15 * tree.weights[:, neck[-2]].sum():
        head = neck[-2]  # the last one is the tip of its nose
    at = neck.index(head)
    for name, its in (("spine", trunk), ("neck", neck[:at]), ("snout", neck[at + 1:])):
        for k, b in enumerate(its, 1):
            said[b] = f"{name} {k}"
    said[head] = "head"
    legs |= inner - set(said)  # these get no name, so that they go to the trunk
    for (side, _), e in zip(SIDES, tips):
        its = [b for b in tree.up(e) if b not in said and b not in legs][::-1]
        if len(its) < 2:
            raise NotFound(f"its {side} wing is {len(its)} bones")
        for k, b in enumerate(its, 1):
            said[b] = f"{side} wing {k}"
    rest = [e for e in tree.ends() if e not in said and e not in legs and e != hips and not any(" wing " in said.get(b, "") for b in tree.up(e))]
    aside = _left(P[neck[-1]] - P[head]) if head != neck[-1] else np.array([1.0, 0, 0])
    ears, tails = {}, []
    for e in rest:
        up = tree.up(e)
        its = [b for b in up if b not in said and b not in legs][::-1]
        if not its or any(b in legs for b in up):
            continue
        by = float((P[its[-1]] - P[head]) @ aside)
        if head in up and P[its[-1], 2] > P[head, 2]:
            if abs(by) < 0.03 * tree.size:  # a crest
                continue
            side = "left" if by > 0 else "right"
            ears.setdefault(side, []).append(its)
        elif P[its[-1], 1] > P[hips, 1] + 0.02 * tree.size:
            tails.append(its)
    for side, some in ears.items():
        if len(ears) == 2:
            for k, b in enumerate(max(some, key=lambda i: P[i[-1], 2]), 1):
                said[b] = f"{side} ear {k}"
    if aloft:  # its legs weren't looked for, and where they trail behind it they reach further back than its tail
        tails = _unpaired(tree, tails)
    if tails:
        for k, b in enumerate(max(tails, key=lambda i: P[i[-1], 1]), 1):
            said[b] = f"tail {k}"
    return tree, said


def _unpaired(tree: Tree, ways: list[list[int]]) -> list[list[int]]:
    """Of the branches behind its hips those that aren't one of a pair of legs: two that leave the trunk each by itself and lie as mirror images. The feathers of a tail
    part from one another further out, on a bone that they share. ``ways``: from where each leaves the trunk to its end."""
    P, middle = tree.places, (tree.low[0] + tree.high[0]) / 2
    by: dict[int, list[int]] = {}
    for way in ways:  # a foot has several ends, and one leg
        by[way[0]] = max(by.get(way[0], way), way, key=lambda w: P[w[-1], 1])
    found = []
    for a in by:
        for b in by:
            one, other = P[by[a][-1]], P[by[b][-1]]
            long = (np.linalg.norm(one - P[tree.parents[a]]) + np.linalg.norm(other - P[tree.parents[b]])) / 2
            off = float(np.linalg.norm([one[0] + other[0] - 2 * middle, one[1] - other[1], one[2] - other[2]]))
            if one[0] > middle > other[0] and one[0] - other[0] > 0.02 * tree.size and off < 0.5 * long:
                found.append((off, a, b))
    pairs: set[int] = set()
    for _, a, b in sorted(found):  # the likest first: a tail between two legs is nobody's other one
        if not {a, b} & pairs:
            pairs |= {a, b}
    return [way for way in ways if way[0] not in pairs]


def _tips(tree: Tree, among: list[int], foot: int) -> list[int]:
    """The ends of its two wings, the left one first: those furthest out on each side, which it has nothing else as far out as."""
    P, middle = tree.places, (tree.low[0] + tree.high[0]) / 2
    out = []
    for side, sign in SIDES:
        far = [e for e in among if sign * (P[e, 0] - middle) > 0.12 * tree.size]
        if not far:
            raise NotFound(f"it has no {side} wing")
        # The way to a wing's end has more bones than one to a feather beside it.
        most = max(sign * (P[e, 0] - middle) for e in far)
        out.append(max((e for e in far if sign * (P[e, 0] - middle) > 0.7 * most), key=lambda e: (len(tree.way(foot, e)), sign * P[e, 0])))
    return out


def _beside(tree: Tree, e: int, tip: int, foot: int) -> bool:
    """Whether an end is a feather or a finger of a wing: it parts from the way to the wing's end out there, and not at its trunk."""
    parts = tree.between(e, tip, foot)
    way = tree.way(foot, tip)
    out = abs(tree.places[way, 0] - (tree.low[0] + tree.high[0]) / 2)
    return bool(abs(tree.places[parts, 0] - (tree.low[0] + tree.high[0]) / 2) > 0.3 * out[-1])


def _inner(tree: Tree, neck: list[int], tips: Sequence[int], root: int) -> set[int]:
    """The bones between its trunk and its wings that are neither wing's: a girdle, which both hang from; and where the file has its ``root`` further out in a wing,
    the first one off the trunk, which begins at the spine then and has the skin of the breast. ``neck``: from its hips, where the tree hangs, to its nose."""
    out = set.intersection(*(set(tree.up(e)) for e in tips))
    off = [b for b in tree.up(root) if b not in out and b not in neck]
    return out | {b for b in off[-1:] if b != root and any(b in tree.up(e) for e in tips)}


def _hung_on(tree: Tree, neck: list[int], inner: set[int], tips: Sequence[int], feet: list[list[int]]) -> Tree:
    """The same with what hangs from its trunk beside a wing (the feathers next to the body, which a rigger gives a bone by itself) on the wing's first bone. It hangs from
    its hips already: in a file that has its root in a wing or behind the trunk these ways go otherwise."""
    P, parents, middle = tree.places, list(tree.parents), (tree.low[0] + tree.high[0]) / 2
    legs = {b for f in feet for e in f for b in tree.up(e)}
    hips = tree.parents.index(-1)
    trunk, top = {hips, *neck, *inner}, max(P[b, 2] for b in [hips, *neck][-2:])
    for (_, sign), tip in zip(SIDES, tips):
        up = tree.up(tip)
        way = up[: next(k for k, b in enumerate(up) if b in trunk)][::-1]
        if not way:
            raise NotFound("a wing hangs from no part of its back")
        near = 0.4 * sign * (P[way[1], 0] - middle) if len(way) > 1 else 0
        for b, p in enumerate(tree.parents):
            if near > 0 and p in trunk and b not in trunk and b not in legs and b != way[0] and P[b, 2] < top:
                mass = tree.weights[:, tree.below(b)].sum(1)
                if mass.sum() > 0:
                    its = mass @ tree.points / mass.sum()
                    # A tail that is swung to one side is nearer to where the legs meet than to a wing.
                    if sign * (its[0] - middle) > near and np.linalg.norm(its - P[way[1]]) < np.linalg.norm(its - P[hips]):
                        parents[b] = way[0]
    return Tree(parents, P, tree.weights, tree.points)


def _two_and_two(P: np.ndarray, feet: list[list[int]], pairs: int, tree: Tree) -> list[list[list[int]]]:
    """The feet as pairs from the back, the left one first: those that stand beside one another. A trunk or a tail that hangs to the ground is
    in the middle, and has none beside it."""
    at = [P[f].mean(0) for f in feet]
    middle = (tree.low[0] + tree.high[0]) / 2
    ways = []
    for i in range(len(feet)):
        for j in range(i + 1, len(feet)):
            if abs(at[i][0] - at[j][0]) > 0.03 * tree.size:
                ways.append((abs(at[i][1] - at[j][1]) + abs(at[i][0] + at[j][0] - 2 * middle), i, j))
    ways.sort()
    if pairs == 1:
        best = [ways[0][1:]] if ways else []
    else:
        some = [(c + d, p, q) for c, *p in ways for d, *q in ways if not set(p) & set(q) and abs(at[p[0]][1] + at[p[1]][1] - at[q[0]][1] - at[q[1]][1]) > 0.1 * tree.size]
        best = list(min(some)[1:]) if some else []
    if len(best) < pairs:
        raise NotFound("its feet don't stand two and two")
    best.sort(key=lambda p: -(at[p[0]][1] + at[p[1]][1]))
    return [sorted((feet[i] for i in p), key=lambda f: -float(P[f, 0].mean())) for p in best]


def _steep(d: np.ndarray) -> bool:
    return bool(d[2] > 0.8 * np.hypot(d[0], d[1]))


def _left(ahead: np.ndarray) -> np.ndarray:
    v = np.array([-ahead[1], ahead[0], 0.0])
    n = np.linalg.norm(v)
    return v / n if n > 1e-9 else np.array([1.0, 0, 0])


def _long(tree: Tree, body: str) -> tuple[Tree, dict[int, str]]:
    """One without legs: its back is the longest way from front to back."""
    P, ends = tree.places, tree.ends()
    long = float(tree.high[1] - tree.low[1])
    middle = (tree.low[0] + tree.high[0]) / 2
    centred = [e for e in ends if abs(P[e, 0] - middle) < 0.12 * long] or ends
    nose, tail = _foremost(tree, centred), max(centred, key=lambda e: P[e, 1] - 0.5 * abs(P[e, 2] - np.median(P[:, 2])))
    way = tree.way(nose, tail)
    if len(way) < 4 or P[tail, 1] - P[nose, 1] < 0.4 * long:
        raise NotFound(f"its back is {len(way)} bones, from {P[nose, 1] - tree.low[1]:.2f} to {P[tail, 1] - tree.low[1]:.2f} of its {long:.2f} m")
    from_nose = lambda i: (P[i, 1] - tree.low[1]) / long  # noqa: E731
    hips = min(way[1:-1], key=lambda i: abs(from_nose(i) - 0.52))
    before = way[: way.index(hips)]
    head = min(before, key=lambda i: abs(from_nose(i) - (0.23 if body == "fish" else 0.07)))
    spine = before[before.index(head) + 1:][::-1]
    snout = before[: before.index(head)][::-1]
    behind = way[way.index(hips) + 1:]
    tree = tree.hung_by(hips)
    P = tree.places
    said = {hips: "hips", head: "head"}
    if body == "snake" and len(spine) > 2:
        said[spine.pop()] = "neck 1"
    for name, its in (("spine", spine), ("snout", snout), ("tail", behind)):
        for k, b in enumerate(its, 1):
            said[b] = f"{name} {k}"
    if body == "fish":
        for side, sign in SIDES:
            out = [e for e in tree.ends() if e not in said and sign * (P[e, 0] - middle) > 0.04 * long and from_nose(e) < 0.6]
            if out:
                e = max(out, key=lambda e: sign * P[e, 0])
                for k, b in enumerate([b for b in tree.up(e) if b not in said][::-1], 1):
                    said[b] = f"{side} fin {k}"
        fins = [n for n in said.values() if " fin " in n]
        if len({n.split(" ")[0] for n in fins}) == 1:  # one alone is no pair
            said = {i: n for i, n in said.items() if n not in fins}
    return tree, said


# -- weights --------------------------------------------------------------------------------------------------
def thickness(its: Named, points: np.ndarray) -> float:
    """How thick the upper halves of its legs are: the middle distance of their skin from the bone."""
    out = []
    for i, n in enumerate(its.names):
        if n.endswith("leg 2"):
            k = next((k for k, p in enumerate(its.parents) if p == i), None)
            on = its.weights[:, i] > 0.5
            if k is None or on.sum() < 8:
                continue
            a, d = its.places[i], its.places[k] - its.places[i]
            t = np.clip((points[on] - a) @ d / max(float(d @ d), 1e-12), 0, 1)
            out.append(float(np.median(np.linalg.norm(points[on] - a - t[:, None] * d, axis=1))))
    return float(np.median(out)) if out else 0.0


def toed(its: Named, points: np.ndarray) -> list[str]:
    """Gives the toes of one on four legs the skin of its feet from their joint on. A rigger that leaves the front of a foot half to the leg above has the two pull it apart as soon
    as they turn against each other, as in every animal that lies on its shanks. Where toes hold their skin already they keep it as it is. Whose it gave."""
    out, at = [], dict(zip(its.names, range(len(its.names))))
    for pair in ("front", "hind"):
        feet, wrong = [], False
        for side in ("left", "right"):
            toes = [at[n] for n in bodies.row(at, f"{side} {pair} toes")]
            if not toes or (leg := its.parents[toes[0]]) < 0:
                continue
            down = its.places[toes[0]] - its.places[leg]
            long = max(float(np.linalg.norm(down)), 1e-9)
            way = down / long + (0, -1, 0)
            much = (points - its.places[toes[0]]) @ (way / max(float(np.linalg.norm(way)), 1e-9)) / (.5 * long) + .5
            held = its.weights[:, [leg, *toes]].sum(1)
            on = held > .5
            much = np.clip(much, 0, 1)
            much = much * much * (3 - 2 * much)
            has = its.weights[:, toes].sum(1)
            beyond = on & (much > .99)
            wrong |= beyond.any() and float((has[beyond] / held[beyond]).mean()) < .75
            feet.append((toes, leg, much, held, has))
        for toes, leg, much, held, has in feet if wrong else ():
            share = np.divide(its.weights[:, toes], has[:, None], out=np.eye(1, len(toes)).repeat(len(points), 0), where=has[:, None] > 1e-6)
            its.weights[:, toes] = share * (much * held)[:, None]
            its.weights[:, leg] = (1 - much) * held
            out.append(its.names[toes[0]][:-2])
    return out


def tidy(weights: np.ndarray, parents: Sequence[int], points: np.ndarray, faces: np.ndarray, least: float = 0.25, soft: float = 0.0) -> tuple[np.ndarray, int]:
    """Takes away what a bone moves far from the rest of what it moves (a beak's tip that goes with a toe): of the pieces of the surface that a
    bone has a hand in, those that do not adjoin what the bone above it moves and those with less than ``least`` of the largest one's
    weight. Points left with next to nothing take their neighbours'. ``soft``: metres over which one bone's hold passes into the next
    one's. ``points`` are one a place. Also how many points lost something."""
    from scipy.sparse import coo_matrix, diags
    from scipy.sparse.csgraph import connected_components
    from scipy.spatial import cKDTree

    w, count = weights.copy(), len(points)
    a, b = np.concatenate([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]]).T
    near = coo_matrix((np.ones(2 * len(a)), (np.r_[a, b], np.r_[b, a])), (count, count)).tocsr()
    whole = connected_components(near, directed=False)[1]
    of_shell = np.stack([np.bincount(whole, w[:, k]) for k in range(w.shape[1])], 1)
    of_shell /= np.maximum(of_shell.sum(1, keepdims=True), 1e-12)
    lost, held = np.zeros(count, bool), {}

    def depth(k: int) -> int:
        return 0 if parents[k] < 0 else 1 + depth(parents[k])

    for k in sorted(range(w.shape[1]), key=depth):
        p = parents[k]
        while p >= 0 and not held[p].any():
            p = parents[p]
        on = np.flatnonzero(w[:, k] > 0.01)
        held[k] = np.zeros(count, bool)
        if len(on) < 2:
            continue
        _, piece = connected_components(near[on][:, on], directed=False)
        much = np.bincount(piece, w[on, k])
        if p >= 0:
            beside = held[p].copy()
            for _ in range(2):
                beside |= near @ beside > 0
            much = much * (np.bincount(piece, beside[on]) > 0)
        if not much.any():
            much = np.bincount(piece, w[on, k])
        off = on[much[piece] <= least * much.max()]
        off = off[of_shell[whole[off], k] < 0.3]  # a shell by itself, a hat or an eye, adjoins nothing and is still this bone's
        w[off, k] = 0
        held[k][on] = True
        held[k][off] = False
        lost[off] = True
    known = w.sum(1) > 0.35
    if not known.any():
        return weights, 0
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
        w[~known] = w[known][cKDTree(points[known]).query(points[~known])[1]]
    if soft > 0:
        long = max(float(np.linalg.norm(points[a] - points[b], axis=1).mean()), 1e-9)
        near = near > 0
        near = diags(1 / np.maximum(np.asarray(near.sum(1)).ravel(), 1)) @ near
        for _ in range(min(round(2 * (soft / long) ** 2), 60)):
            w = 0.5 * w + 0.5 * (near @ w)
    return w, int(lost.sum())
