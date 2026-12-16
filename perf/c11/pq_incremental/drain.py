"""Match the complete paired replay, retaining extra stream-sink charges."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from piece import check, rows

FIELDS = ("calls points ends corrected collapses segments contours multi multi_edges "
          "path_capacity edge_capacity packed_capacity peak_chain").split()


def main(root):
    archive = {(r["shot"], r["phase"], r["arm"]): r
               for r in rows(Path(__file__).with_name("piece.tsv"))}
    data = []
    for name in ("standing_wave", "tetrahedron", "physics", "camera_pixels"):
        lines = (root / ("drain-" + name + ".log")).read_text().splitlines()
        previous = (root / ("piece-" + name + ".log")).read_text().splitlines()
        check([s for s in lines if not s.startswith(("D\t", "B\t"))] ==
              [s for s in previous if not s.startswith("C\t")], name)
        charges = iter(line.split() for line in lines if line.startswith(("D\t", "B\t")))
        for phase in ("cold", "revision"):
            banks = {}
            for arm in ("total", "recent", "bounded", "compulsory", "used"):
                tag, side, bank, *counts = next(charges)
                check((tag, side, bank) == ("D", phase, arm), (name, phase, arm))
                v = dict(zip(FIELDS, map(int, counts), strict=True))
                if arm != "used":
                    ref = archive[name, phase, arm]
                    check((counts[0], counts[1]) == (ref["strokes"], ref["points"]), ref)
                check(v["points"] == v["segments"] + v["collapses"], v)
                check(v["multi_edges"] <= v["segments"] and v["contours"] <= v["ends"], v)
                check(v["packed_capacity"] >= 8*v["segments"] + 12*v["contours"], v)
                banks[arm] = v
            tag, side, path, packed = next(charges)
            check((tag, side) == ("B", phase), side)
            for arm, v in banks.items():
                check(all(x <= banks["total"][k] for k, x in v.items()), v)
                peaks = (path, packed) if arm == "total" else ("-", "-")
                data.append((name, phase, arm, *v.values(), *peaks))
        check(not list(charges), name)
    print("shot", "phase", "arm", *FIELDS, "six_path", "six_packed", sep="\t")
    for row in data:
        print(*row, sep="\t")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
