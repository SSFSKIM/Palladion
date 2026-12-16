"""Check consumer transcripts and the active-stroke join of the direct sink."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from piece import check, rows


def main(root):
    p = Path(__file__).resolve().parent
    stats = {(r["shot"], r["phase"]): r for r in rows(p / "drain.tsv") if r["arm"] == "used"}
    direct = {(r["name"], r["phase"]): r for r in rows(p / "novel.tsv")
              if r["stage"] == "flat" and r["policy"] == "direct"}
    result = []
    for name in ("standing_wave", "tetrahedron", "physics", "camera_pixels"):
        trace = (root / ("address-" + name + ".log")).read_text().splitlines()
        previous = (root / ("drain-" + name + ".log")).read_text().splitlines()
        check([s for s in trace if not s.startswith("A\t")] == previous, name)
        charges = iter(s.split() for s in trace if s.startswith("A\t"))
        for side in ("cold", "revision"):
            a, job, *values = next(charges)
            check([a, job] == ["A", side], name)
            frames, headers, calls, segments, contours, sweeps, arcs, accepted, gets = map(int, values)
            d, r = direct[name, side], stats[name, side]
            check(frames == int(d["frames"])-int(d["same"]) and headers == int(d["tiles"]), d)
            check([str(calls), str(segments), str(contours)] ==
                  [r["calls"], r["segments"], r["contours"]], r)
            check(sweeps >= 0 and gets >= 0 and 0 <= accepted <= arcs, name)
            result.append([name, side, *values])
        check(not list(charges), name)
    print("shot\tphase\tframes\theaders\tstrokes\tsegments\tcontours\tsweeps\tarcs\taccepted\tgets")
    for row in result:
        print(*row, sep="\t")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
