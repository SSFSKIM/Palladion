"""The fiftieth's pages say what its records hold: the first set once more, the second set, and the first set's 3D made again with lamps."""
import json

from perf.c11 import unseen
from perf.c11.test_unseen_49 import LARGE, SMALL, five, later

RECORD = lambda which, name="reading": json.loads((unseen.SETS/which/f"{name}.json").read_text())
before, now, sharp = (RECORD("1", n) for n in ("reading-49", "reading-50", "reading-50-sharp"))
second, again = RECORD("2"), RECORD("1-again")
ALL = tuple(unseen.AIMS)


def family(record, name, seconds=unseen.newly, size=SMALL):
    return five(record, [n for n, a in record["shots"].items() if a["family"] == name], seconds, size)


def per_thousand(record, names):
    """Seconds of first videos for a thousand different pictures: what holds can't improve."""
    rows = [record["sizes"][SMALL][n] for n in names]
    return 1000*sum(map(unseen.newly, rows))/sum(r["masters"][0]["rendered"] for r in rows)


def second_table():
    out = ["| Seconds for five minutes | Aim | the first set, whose shots are known | **the second set, by nobody seen** | again | a thousand different pictures |", "|---|---:|---:|---:|---:|---:|"]
    for f in ALL:
        names = [n for n, a in second["shots"].items() if a["family"] == f]
        out.append(f"| {f} | {unseen.AIMS[f]['aim']} | {family(now, f):.0f} | **{family(second, f):.0f}** | {family(second, f, later):.0f} | {per_thousand(second, names):.1f} |")
    return out


def second_shots():
    out = ["| Shot | By | Lasts, s | Different pictures | **First video, s** | again | after the change: whole command | GPU at work |", "|---|---|---:|---:|---:|---:|---:|---:|"]
    for n, a in second["shots"].items():
        r = second["sizes"][SMALL][n]
        m = r["masters"][0]
        out.append(f"| `{n}` | {a['maker'].split()[0]} | {m['frames']/m['fps']:.0f} | {m['rendered']/m['frames']:.0%} | **{unseen.newly(r):.1f}** | {later(r):.1f} | {r['changed']['wall_s']:.1f} | {r['load']['gpu']:.0f}% |")
    return out


def lit_table(sizes):
    """The first set's 3D with its light baked by hand, and the same topics by new authors with lamps. `sizes`: {shot: (lines, lines, package MB, package MB)}."""
    out = ["| | Lines of script and shader, baked | with lamps | Package, MB, baked | with lamps | Five minutes, s, baked | **with lamps** |", "|---|---:|---:|---:|---:|---:|---:|"]
    for n in again["shots"]:
        a, b, c, d = sizes[n]
        out.append(f"| `{n}` | {a:,} | {b:,} | {c} | {d} | {five(now, [n], unseen.newly):.0f} | **{five(again, [n], unseen.newly):.0f}** |")
    return out


def lines(which, shot):
    return sum(len(p.read_text().splitlines()) for p in (unseen.SETS/which/shot).glob("*") if p.suffix in (".py", ".slang") and p.name not in ("changed.py", "pages.py"))


PACKAGES = dict(saddle=(136, 13), hub_gear=(18, 41), reading_room=(168, 51), container_port=(85, 25))  # megabytes of what `--build` writes, on the host of the reading


def sentences():
    first = lambda n: f"{unseen.newly(before['sizes'][SMALL][n]):.1f} → {unseen.newly(now['sizes'][SMALL][n]):.1f}"
    was, is_ = ([round(family(r, f)) for f in ALL] for r in (before, now))
    new = [round(family(second, f)) for f in ALL]
    times = sorted(later(now["sizes"][SMALL][n])/later(sharp["sizes"][SMALL][n]) for n in sharp["shots"])
    kirchhoff, own = now["passes"]["kirchhoff"], now["sizes"][SMALL]["kirchhoff"]["masters"][0]["frames"]/18000
    return {
        "unseen-1-50.md": [
            f"mathematics {was[0]} → {is_[0]} s, science {was[1]} → {is_[1]}, 3D {was[2]} → {is_[2]}, the illustrated film {was[3]} → {is_[3]}",
            f"`ivt` {first('ivt')} s, `fourier` {first('fourier')}",
            f"`reading_room` {first('reading_room')} s, `cats` {first('cats')}",
            f"`saddle` {first('saddle')} s, `hub_gear` {first('hub_gear')}, `container_port` {first('container_port')}",
            f"four passes gave {', '.join(f'{x*own:.1f}' for x in kirchhoff[:-1])} and {kirchhoff[-1]*own:.1f} s",
            f"Blur costs these seven {times[0]:.1f} to {times[-1]:.1f} times their time",
        ],
        "unseen-2.md": [f"Five minutes of mathematics take {new[0]} s, of science {new[1]}, of 3D under real lamps {new[2]}, of illustrated film {new[3]}"],
        "README.md": [f"mathematics | {new[0]}, made again {round(family(second, ALL[0], later))} |", f"of their science | {new[1]}, again {round(family(second, ALL[1], later))} |",
                      f"of their 3D, under lamps | {new[2]}, again {round(family(second, ALL[2], later))} |", f"of their illustrated film | {new[3]}, again {round(family(second, ALL[3], later))} |"],
    }


def test_the_fiftieths_pages_say_what_its_records_hold():
    page = lambda n: unseen.SETS.with_name(n).read_text()
    for table in "\n".join([*unseen.landings(before, now, sharp), "", *unseen.waits(before, now), "", *unseen.loads(now)]).split("\n\n"):
        assert table in page("unseen-1-50.md")
    sizes = {n: (lines("1", n), lines("1-again", n), *PACKAGES[n]) for n in again["shots"]}
    for table in (second_table(), second_shots(), lit_table(sizes)):
        assert "\n".join(table) in page("unseen-2.md")
    assert "\n".join(unseen.spread(second)) in page("confidence.md")
    for name, said in sentences().items():
        text = " ".join(page(name).replace("**", "").split())
        for one in said:
            assert one in text, (name, one)


if __name__ == "__main__":
    sizes = {n: (lines("1", n), lines("1-again", n), *PACKAGES[n]) for n in again["shots"]}
    print(*second_table(), "", *second_shots(), "", *lit_table(sizes), "", *(f"{p}: {s}" for p, v in sentences().items() for s in v), sep="\n")
