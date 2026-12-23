"""Which topics the next shots nobody here has seen are written on. See unseen.md."""
import argparse
from hashlib import sha256
import re

from . import suite
from .evidence import require
from .panel import masters

SPACE = dict(
    mathematics=("a Möbius strip made from a rectangle", "the cone and the sections planes cut from it", "stereographic projection of a globe",
                 "the five regular solids and their duals", "a gradient path down a landscape", "why a saddle is not a peak"),
    object=("a mechanical watch", "a pin-tumbler lock and its key", "one cylinder of a four-stroke engine", "a bicycle's hub gear",
            "a camera lens and its aperture", "a music box"),
    interior=("a kitchen from dawn to noon", "a reading room at night", "a woodworking shop", "a railway carriage at dusk",
              "a greenhouse", "a small theatre before the play"),
    outdoors=("a lighthouse and its coast", "a village with a windmill", "a suspension bridge", "a container port",
              "a terraced hillside after rain", "an observatory on a ridge"))
FILMS = ("why we sleep", "how a vaccine teaches the body", "what would happen if the Moon were gone", "how a city gets its water",
         "the life of a star", "how ants find the shortest way", "why the deep sea glows", "how bread rises", "where a lost phone call goes",
         "why cats land on their feet")
FAMILIES = dict(mathematics=(("calcab", "linalg"), 4), science=(("ap1", "ap2", "apchem"), 4))


def draw(tree, used=()):
    """The topics for a frozen tree: ordered by a hash of its commit, so that nobody knows or chooses them before it is frozen.
    `used` names those of earlier sets."""
    require(re.fullmatch("[0-9a-f]{40}", tree), "a whole commit")
    taken = {s[1][0] for s in suite.SHOTS.values()} | set(used)

    def order(names):
        return [n for n in sorted(names, key=lambda n: sha256(f"c11-unseen-v1/{tree}/{n}".encode()).digest()) if n not in taken]

    out = {}
    for family, (series, count) in FAMILIES.items():
        chapters = order({r["project"] for r in masters.load() if r["project"].split("-")[0] in series})
        firsts = [next(c for c in chapters if c.startswith(s+"-")) for s in series]  # each series once, then whatever comes next
        out[family] = (firsts + [c for c in chapters if c not in firsts])[:count]
    out["3D with light"] = [order(topics)[0] for topics in SPACE.values()]
    out["illustrated film"] = order(FILMS)[:1]
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", help="the frozen tree's whole commit")
    parser.add_argument("--used", nargs="*", default=(), help="topics of earlier sets")
    args = parser.parse_args()
    for family, topics in draw(args.tree, args.used).items():
        print(family, *topics, sep="\n  ")
