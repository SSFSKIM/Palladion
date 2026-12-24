import json

from perf.c11 import unseen

SMALL, LARGE = "1920x1080", "3840x2160"
before, now, sharp, old_curves, curves = (json.loads((unseen.SETS/"1"/f"{n}.json").read_text()) for n in ("reading-48", "reading-49", "reading-49-sharp", "reading-curves-before", "reading-curves-after"))
FLAT = ("accumulation", "fourier", "vector_spaces", "ivt")


def later(row):
    return sum(m["seconds"] for m in row["masters"])/2


def five(record, names, seconds, size=SMALL):
    rows = [record["sizes"][size][n] for n in names]
    return 18000*sum(map(seconds, rows))/sum(r["masters"][0]["frames"] for r in rows)


def family(record, name, seconds=unseen.newly):
    return five(record, [n for n, a in record["shots"].items() if a["family"] == name], seconds)


def curves_table():
    """C3's curves on the shots without 3D, before and after, the first time and again."""
    out = ["| Seconds a video | first, before | **first, after** | again, before | again, after | whole command, before | after | 4K first, before | after |", "|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for n in (*FLAT, "orbits"):
        (a, b), (c, d) = ([r["sizes"][s][n] for r in (old_curves, curves)] for s in (SMALL, LARGE))
        out.append(f"| `{n}` | {unseen.newly(a):.1f} | **{unseen.newly(b):.1f}** | {later(a):.1f} | {later(b):.1f} | {a['nothing']['wall_s']:.1f} | {b['nothing']['wall_s']:.1f} | {unseen.newly(c):.1f} | {unseen.newly(d):.1f} |")
    return out


def sentences():
    """What the pages say in words, worked out from the records."""
    first = lambda n: f"{unseen.newly(before['sizes'][SMALL][n]):.1f} → {unseen.newly(now['sizes'][SMALL][n]):.1f}"
    maths, science, solid, film = ((round(family(before, f)), round(family(now, f))) for f in unseen.AIMS)
    blur = lambda n: later(now["sizes"][SMALL][n])/later(sharp["sizes"][SMALL][n])
    seven = [n for n in sharp["shots"]]
    times = sorted(map(blur, seven))
    four = round(five(old_curves, FLAT, unseen.newly)), round(five(curves, FLAT, unseen.newly))
    return {
        "unseen-1-49.md": [
            f"five minutes of mathematics are finished in {maths[1]} s where the forty-eighth took {maths[0]}, of science in {science[1]} where it took {science[0]}, of 3D in {solid[1]} where it took {solid[0]}. The illustrated film stands at {film[1]}, from {film[0]}.",
            f"`ivt`, whose scene is nearly all described by the processors, {first('ivt')} s",
            f"`kirchhoff` {first('kirchhoff')} s, `forces` {first('forces')}",
            f"`saddle` {first('saddle')} s, `container_port` {first('container_port')}, `hub_gear` {first('hub_gear')}",
            f"Blur costs these seven {times[0]:.1f} to {times[-1]:.1f} times their time",
            f"{four[0]} → {four[1]} s for the first five minutes of the four",
        ],
        "README.md": [f"mathematics | {maths[1]}, made again {round(family(now, 'mathematics', later))} |", f"of their science | {science[1]}, again {round(family(now, 'science', later))} |",
                      f"of their 3D | {solid[1]}, again {round(family(now, '3D with light', later))}; again without motion blur {round(five(dict(sizes={SMALL: {**now['sizes'][SMALL], **sharp['sizes'][SMALL]}}), [n for n, a in now['shots'].items() if a['family'] == '3D with light'], later))} |",
                      f"of their illustrated film | {film[1]}, again {round(family(now, 'illustrated film', later))}; again without motion blur {round(five(sharp, ['cats'], later))} |",
                      "the same four at 4K | {}, {}, {} and {:,} |".format(*(round(five(now, [n for n, a in now["shots"].items() if a["family"] == f], unseen.newly, LARGE)) for f in unseen.AIMS))],
        "confidence.md": [f"mathematics {maths[1]} s, then {round(family(now, 'mathematics', later))}; 3D {solid[1]}, then {round(family(now, '3D with light', later))}"],
    }


def test_the_newest_landings_pages_say_what_its_records_hold():
    raw = unseen.SETS.with_name("unseen-1-49.md").read_text()
    for table in ("\n".join([*unseen.landings(before, now, sharp), "", *unseen.waits(before, now), "", *unseen.loads(now), "", *curves_table()])).split("\n\n"):
        assert table in raw
    for page, said in sentences().items():
        text = " ".join(unseen.SETS.with_name(page).read_text().replace("**", "").split())
        for one in said:
            assert one in text, page


if __name__ == "__main__":
    print(*unseen.landings(before, now, sharp), "", *curves_table(), "", *unseen.waits(before, now), "", *unseen.loads(now), "", *unseen.spread(now), "", *(f"{p}: {s}" for p, v in sentences().items() for s in v), sep="\n")
