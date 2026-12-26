"""The first round's page says what its record holds: wide-1.md."""
import json
import statistics

from perf.c11 import wide

AT = wide.HERE/"1"
FILMS = json.loads((AT/"round.json").read_text())["films"]
SAID = json.loads((AT/"judges.json").read_text())
TIMES = json.loads((AT/"reading.json").read_text())["sizes"]["1920x1080"]


def table():
    out = ["| The film that it is drawn from | Rather ours? | The other is behind | **First video, s** | Pictures a second |", "|---|---|---|---:|---:|"]
    for field, film in sorted(FILMS.items(), key=lambda f: -TIMES[f[0]]["first"]["seconds"]):
        rows = [r for r in SAID if r["field"] == field and "ours" in r]
        yes = ["yes" if r["rather"] == "ours" else "no" for r in rows]
        v = TIMES[field]["first"]
        out.append(f"| {wide.plain(film['title'])} ([{field.replace('_', ' ')}](wide/1/{field}/report.md)) | {' and '.join(sorted(set(yes)))} | {', '.join(r['other'] for r in rows)} | **{v['seconds']:.1f}** | {v['frames']/v['seconds']:.0f} |")
    return out


def beside():
    """[(field, its opponent, that one's strength, how many of the three judges would rather have made ours, how many find that ours moves better)]."""
    said, picks, out = json.loads((AT/"best.json").read_text()), json.loads((wide.HERE/"picks.json").read_text()), []
    for pair in said["pairs"]:
        if "ours" in pair.values():
            our = "A" if pair["A"] == "ours" else "B"
            other = picks[pair["field"]][int(pair["B" if our == "A" else "A"][-1])-1]
            words = [r for judge in said["judges"].values() for r in judge if r["pair"] == pair["pair"]]
            out.append((pair["field"], other["title"], other["strength"], *(sum(w[k] == our for w in words) for k in ("rather", "moves"))))
    return sorted(out, key=lambda r: (-r[2], r[3], r[0]))


def best_table():
    return ["| Field | The free film | How strong it is | Rather ours, of 3 | Ours moves better, of 3 |", "|---|---|---:|---:|---:|",
            *(f"| {f.replace('_', ' ')} | {title} | {strong} | **{yes}** | {moves} |" for f, title, strong, yes, moves in beside())]


def test_the_page_says_how_ours_stood_beside_the_best_free_films():
    page = (wide.HERE.parent/"wide-1.md").read_text()
    assert "\n".join(best_table()) in page
    won = [r for r in beside() if r[3] >= 2]
    assert len(won) == 7 and "in seven of twelve" in page and all(r[3] == 3 for r in won) and not [r for r in won if r[2] == 5]
    assert sum(r[4] >= 2 for r in beside()) == 9 and "in nine of twelve" in page


def test_the_rounds_page_says_what_its_record_holds():
    page = (wide.HERE.parent/"wide-1.md").read_text()
    assert "\n".join(table()) in page
    ours = [f for f in FILMS if all(r["rather"] == "ours" for r in SAID if r["field"] == f and "ours" in r)]
    text = " ".join(page.replace("**", "").split())
    assert len(ours) == 10 and "ten of the twelve" in text
    seconds = sorted(r["first"]["seconds"] for r in TIMES.values())
    assert f"{seconds[0]:.1f} to {seconds[-1]:.0f} s, half of them under {statistics.median_high(seconds):.0f}" in text


if __name__ == "__main__":
    print(*table(), "", *best_table(), sep="\n")
