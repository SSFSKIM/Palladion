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


def test_the_rounds_page_says_what_its_record_holds():
    page = (wide.HERE.parent/"wide-1.md").read_text()
    assert "\n".join(table()) in page
    ours = [f for f in FILMS if all(r["rather"] == "ours" for r in SAID if r["field"] == f and "ours" in r)]
    text = " ".join(page.replace("**", "").split())
    assert len(ours) == 10 and "ten of the twelve" in text
    seconds = sorted(r["first"]["seconds"] for r in TIMES.values())
    assert f"{seconds[0]:.1f} to {seconds[-1]:.0f} s, half of them under {statistics.median_high(seconds):.0f}" in text


if __name__ == "__main__":
    print(*table(), sep="\n")
