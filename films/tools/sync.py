"""The records C10 owes for a finished film (docs/doperpowers/plans/2026-12-05-p1-c10-integration-videos.md, M3).

    python3 films/tools/sync.py cues FILM_OUT > cues.json          # the events that start on a word
    python3 films/tools/sync.py draw cues.json --seed N > words.json   # 20 of them for a listener, without their times
    python3 films/tools/sync.py score cues.json words.json heard.json  # against the onsets heard in the master

FILM_OUT is a film's output after `--storyboard`: the words' times are read from each scene's package and the events from
its storyboard's table of actions, which names a word only where an action starts in that word's frame. So that the
picture meets the word as the recording's alignment has it is given: what shows sync is the listener's score. Left out are
actions pinned by their end (the table rounds an end to 0.1 s) and those on a line's first word. One that had to wait for
an earlier action is named by the build's LateCueWarnings, and a film has none.
"""
import argparse
import json
from pathlib import Path
import random
import re
import sys

FLICKS = 705_600_000


def spoken(package, rate):
    """[(word, seconds in the scene, how its line begins)], as the package holds them."""
    from palladion.ir import schema_fb as fb
    from palladion.ir.container import ir_span
    data = Path(package).read_bytes()
    p = fb.ScenePackage.GetRootAs(data, ir_span(data)[0])
    c, solved, out = p.Composition(), p.Baked(), []
    for i in range(c.NarrationsLength()):
        n = c.Narrations(i)
        text, start = n.Text().decode(), solved.Solved(n.Interval()).Start()
        for k in range(n.WordsLength()):
            w = n.Words(k)
            out.append((text[w.C0():w.C1()], start/rate + w.T0()/FLICKS, text[:40]))
    return out


def cues(out):
    film = json.loads((out/"film.film.json").read_text())
    rate, at, rows = film["rate"][0]/film["rate"][1], 0, []
    for shot in film["shots"]:
        words = spoken(out/shot["package"], rate)
        table = (out/shot["package"]).with_suffix(".storyboard.md").read_text().split("## Actions")[1].split("## Findings")[0]
        for line in table.splitlines():
            cells = [c.strip() for c in re.split(r"(?<!\\)\|", line)[1:-1]]
            if len(cells) < 7 or not cells[0].isdigit():
                continue
            named = re.match(r'"([^"]+)"', cells[6])
            if not named or not shot["first"] <= int(cells[0]) < shot["end"]:
                continue
            seen = int(cells[0])/rate
            word, said, key = min((w for w in words if w[0] == named[1]), key=lambda w: abs(w[1] - seen))
            rows.append(dict(shot=shot["name"], line=cells[4], action=cells[3], word=word, narration=key,
                             seen=round(at + seen - shot["first"]/rate, 4), said=round(at + said - shot["first"]/rate, 4),
                             frames_off=round((seen - said)*rate, 2)))
        at += (shot["end"] - shot["first"])/rate
    return rows


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("cues").add_argument("out", type=Path)
    d = sub.add_parser("draw")
    d.add_argument("cues", type=Path), d.add_argument("--seed", type=int, required=True), d.add_argument("--count", type=int, default=20)
    s = sub.add_parser("score")
    for name in ("cues", "words", "heard"):
        s.add_argument(name, type=Path)
    a = p.parse_args()
    if a.cmd == "cues":
        rows = cues(a.out)
        late = [r for r in rows if abs(r["frames_off"]) > 1]
        print(json.dumps(rows, indent=1))
        print(f"{len(rows)} events start on a word, {len(late)} more than a frame off", *late, sep="\n", file=sys.stderr)
        return
    rows = json.loads(a.cues.read_text())
    if a.cmd == "draw":
        pool = {r["said"]: i for i, r in enumerate(rows)}  # one event to a word
        chosen = sorted(random.Random(a.seed).sample(sorted(pool.values()), a.count))
        # about where to listen: the whole second before and after, never the time itself
        print(json.dumps([dict(id=i, word=rows[i]["word"], narration=rows[i]["narration"], listen_from=int(rows[i]["said"]) - 1,
                               listen_to=int(rows[i]["said"]) + 3) for i in chosen], indent=1))
        return
    heard = {h["id"]: h["onset"] for h in json.loads(a.heard.read_text())}
    off = []
    for w in json.loads(a.words.read_text()):
        r = rows[w["id"]]
        off.append(1000*(r["seen"] - heard[w["id"]]))
        print(f"{r['said']:8.2f} s  {r['word']:16} picture {off[-1]:+6.0f} ms from the word heard  ({r['action']}, line {r['line']})")
    near, worst = sum(abs(x) <= 100 for x in off), max(map(abs, off))
    print(f"{near} of {len(off)} within 100 ms ({100*near/len(off):.0f}%, 90% asked); the farthest {worst:.0f} ms (200 allowed)")
    sys.exit(near < .9*len(off) or worst > 200)


if __name__ == "__main__":
    main()
