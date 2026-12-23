"""Does the new renderer's lead on the shots it was tuned on carry over to shots nobody tuned? See renderer-transfer.md."""
import argparse
from collections import defaultdict
import gzip
import json
from pathlib import Path
from statistics import mean, median

from . import evidence, suite

RECORD = Path(__file__).with_name("renderer-transfer.json.gz")
# What the new renderer's authors had measured and optimized on (cpp/render/source/tests/video.py's SHOTS), fixed
# 2026-12-22, before any other shot was timed on it.
TUNED = ("linearity", "recap", "projectile", "illustration")
# Shots of the library that are the repository's examples too, which its authors draw in their tests. Its frame layer was timed
# on vertex_form and checked on circle_area.
EXAMPLES = ("vertex_form", "circle_area", "camera_pixels")
GROUPS = ("tuned", "untouched", "3D and mixed", "examples", "held out")
# Untouched too, but made afterwards to test what `illustration` showed, and longer than the other fourteen together: a row of its own.
RAINDROP = "one raindrop"
RENDERERS = dict(today="the renderer before", default="the new one")
DREW = dict(today="present", default="loop")  # what each row's own report must say
TURNS = ("again", "first")  # a video from a daemon that has made one, and its first


def group(name):
    if name in TUNED:
        return "tuned"
    if name in EXAMPLES or name not in suite.SHOTS:
        return "examples"
    family, project = suite.SHOTS[name][:2]
    return "held out" if project in evidence.ANCHORS else "untouched" if family in ("math", "illustration") else "3D and mixed"


def pack(reports):
    """{preset: {shot: {frames, drawn, seconds: {renderer: {turn: [a whole command's seconds, a block each]}}}}} of
    cpp/media/tests/loop_time.py's rows."""
    out = defaultdict(dict)
    for r in (r for report in reports for r in report["rows"]):
        evidence.require(r["refused"] == 0 and r["renderer"] == DREW[r["path"]], f"{r['package']}: {r['path']} was drawn by {r['renderer']}")
        shot = out[r["preset"]].setdefault(r["package"], dict(frames=r["frames"], drawn=r["drawn"], seconds={}))
        shot["seconds"].setdefault(r["path"], {}).setdefault(r["turn"], []).append(round(r["wall"], 3))
    for shots in out.values():
        for name, shot in shots.items():
            blocks = {len(shot["seconds"][p][t]) for p in RENDERERS for t in TURNS}
            evidence.require(shot["seconds"].keys() == RENDERERS.keys() and len(blocks) == 1 and min(blocks) >= 2, f"{name}: uneven blocks")
    return out


def score(shots, turn):
    """{group: how many shots, seconds of each renderer, its lead by total and by median shot, where it is slower}."""
    out = {}
    for g in (*GROUPS, RAINDROP):
        mine = {n: s["seconds"] for n, s in shots.items() if (RAINDROP if n == "raindrop" else group(n)) == g}
        if mine:
            total = {p: sum(mean(s[p][turn]) for s in mine.values()) for p in RENDERERS}
            out[g] = dict(shots=len(mine), seconds=total, lead={p: total["today"]/total[p] for p in RENDERERS},
                          median={p: median(mean(s["today"][turn])/mean(s[p][turn]) for s in mine.values()) for p in RENDERERS},
                          # in every block, whose two were timed one after the other; or it is undecided
                          slower={p: sorted(n for n, s in mine.items() if all(b > a for a, b in zip(s["today"][turn], s[p][turn]))) for p in RENDERERS})
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", nargs="+", type=Path, help="write the record anew from these reports of loop_time.py")
    args = parser.parse_args()
    if args.pack:
        record = pack([json.loads(p.read_text()) for p in args.pack])
        RECORD.write_bytes(gzip.compress(json.dumps(record, sort_keys=True).encode(), mtime=0))
    for preset, shots in json.loads(gzip.decompress(RECORD.read_bytes())).items():
        for turn in TURNS:
            print(f"\n{preset}, {'a later' if turn == 'again' else 'the first'} video: seconds, lead by total, by median shot")
            for g, s in score(shots, turn).items():
                print(f"  {g} ({s['shots']}): " + "; ".join(f"{RENDERERS[p]} {s['seconds'][p]:.1f} x{s['lead'][p]:.2f} x{s['median'][p]:.2f}" for p in RENDERERS),
                      *(f"slower with {RENDERERS[p]}: {', '.join(names)}" for p, names in s["slower"].items() if names), sep="\n      ")
