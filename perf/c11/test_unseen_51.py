"""The fifty-first's page says what its records hold: the second set, the lamps', the wide films and the first set, beside the fiftieth."""
import json

from perf.c11 import unseen
from perf.c11.test_unseen_49 import SMALL, five, later

RECORD = lambda which, name: json.loads((unseen.SETS/which/f"{name}.json").read_text())
SETS = {w: (RECORD(w, was), RECORD(w, "reading-51")) for w, was in (("2", "reading"), ("1-again", "reading"), ("../wide/1", "reading"), ("1", "reading-50"))}
SHARP = {w: RECORD(w, "reading-51-sharp") for w in ("2",)}
FAMILIES = tuple(unseen.AIMS)
HEAD = "| | Aim | the fiftieth | **the fifty-first** | again | without blur |", "|---|---:|---:|---:|---:|---:|"


def cell(v):
    return "–" if v is None else f"{v:.0f}" if v >= 100 else f"{v:.1f}"


def bare(which, names):
    """First videos without blur, of shots that have it."""
    rows = SHARP.get(which, {"shots": {}})
    return five(rows, names, unseen.newly) if set(names) <= rows["shots"].keys() else None


def families():
    out = ["| Seconds for five minutes " + HEAD[0][2:], HEAD[1]]
    for which, label in (("2", "{}"), ("1-again", "{}, the first set's topics under lamps"), ("1", "{}, the first set, whose shots are known")):
        was, now = SETS[which]
        for f in FAMILIES:
            if names := [n for n, a in now["shots"].items() if a["family"] == f]:
                out.append(f"| {label.format(f)} | {unseen.AIMS[f]['aim']} | {cell(five(was, names, unseen.newly))} | **{cell(five(now, names, unseen.newly))}** | {cell(five(now, names, later))} | {cell(bare(which, names))} |")
    return out


def shots(which):
    was, now = SETS[which]
    out = ["| Seconds a video | Lasts, s | the fiftieth | **the fifty-first** | again | without blur | GPU at work | Power, W |", "|---|---:|---:|---:|---:|---:|---:|---:|"]
    for n in now["shots"]:
        a, r = was["sizes"][SMALL][n], now["sizes"][SMALL][n]
        m, plain = r["masters"][0], SHARP.get(which, {"shots": {}})
        sharp = unseen.newly(plain["sizes"][SMALL][n]) if n in plain["shots"] else None
        out.append(f"| `{n}` | {m['frames']/m['fps']:.0f} | {cell(unseen.newly(a))} | **{cell(unseen.newly(r))}** | {cell(later(r))} | {cell(sharp)} | {r['load']['gpu']:.0f}% | {r['load']['watts']:.0f} |")
    return out


def tables():
    return [families(), *(shots(w) for w in SETS), unseen.waits(*SETS["2"])]


def rows():
    """The overview's rows of what somebody gets."""
    was, now = SETS["2"]
    five_ = lambda f, seconds: round(five(now, [n for n, a in now["shots"].items() if a["family"] == f], seconds))
    films = sorted(unseen.newly(r) for r in SETS["../wide/1"][1]["sizes"][SMALL].values())
    return [f"| {label} | {five_(f, unseen.newly)}, {word} {five_(f, later)} |" for label, f, word in zip(
        ("Five minutes of a new author's mathematics", "of their science", "of their 3D, under lamps", "of their illustrated film"), FAMILIES, ("made again", "again", "again", "again"))] + [
        f"| Eight seconds of a new author's best film, on any subject | {films[0]:.1f} to {films[-1]:.0f}, half of them under {int(films[5])+1} |"]


def test_the_fifty_firsts_page_says_what_its_records_hold():
    page = unseen.SETS.with_name("unseen-51.md").read_text()
    for table in tables():
        assert "\n".join(table) in page, table[2]
    overview = unseen.SETS.with_name("README.md").read_text()
    for row in rows():
        assert row in overview, row


if __name__ == "__main__":
    print("\n\n".join("\n".join(t) for t in [*tables(), rows()]))
