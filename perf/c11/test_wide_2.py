"""The second round's page says what its record holds: wide-2.md."""
import json
import statistics

from perf.c11 import wide
from perf.c11.test_wide_1 import TIMES as BEFORE

AT, PAGE = wide.HERE/"2", wide.HERE.parent/"wide-2.md"
FILMS = json.loads((AT/"round.json").read_text())["films"]
FIRST = json.loads((wide.HERE/"1/round.json").read_text())["films"]
TIMES = json.loads((AT/"reading.json").read_text())["sizes"]["1920x1080"]
AGAIN, BEST_BEFORE = (json.loads((wide.HERE/f"1/reading-{n}.json").read_text())["sizes"]["1920x1080"] for n in (52, 51))  # the first round's scripts by two landings
NOW_54 = json.loads((AT/"reading-54.json").read_text())["films"]  # each film's first video again, by the landing after next
MADE = dict(animals_and_people="by hand: lids, 126,000 hairs, iris", astronomy="none in it", buildings_and_cities="by hand: the statue", chemistry="by hand: tree and crystals", drawn_and_strange="by hand: beast, bird, meadow",
            food="by hand: all the fruit", history="by hand: every man, boat and tree", language_and_letters="none in it", life_and_the_body="by hand: every virus", mathematics_in_space="none in it", medicine="by hand: flesh, vessels, slime",
            music="by hand: both people, as flat cut-outs with a shadow")
name = lambda field: field.replace("_", " ")


def said(record, mine):
    """{field: for each judge whether `mine` is the one they would rather have made, and whether it moves better}, over the pairs that have it."""
    out = {}
    for pair in record["pairs"]:
        if mine in pair.values():
            our = "A" if pair["A"] == mine else "B"
            words = [r for judge in record["judges"].values() for r in judge if int(r["pair"]) == pair["pair"]]
            out[pair["field"]] = dict(other=pair["B" if our == "A" else "A"], rather=[w["rather"] == our for w in words], moves=[w["moves"] == our for w in words])
    return out


def beside(at):
    return said(json.loads((wide.HERE/at/"best.json").read_text()), "ours")


BEST, OLD, NOW = beside("2"), beside("1"), said(json.loads((AT/"then-now.json").read_text()), "second")


def best_table():
    picks, rows = json.loads((wide.HERE/"picks.json").read_text()), []
    for field, r in BEST.items():
        other = picks[field][int(r["other"][-1])-1]
        rows.append((-other["strength"], sum(r["rather"]), field, other["title"], sum(r["moves"]), sum(OLD[field]["rather"]) if field in OLD else "–"))
    return ["| Field | The free film | How strong it is | Rather ours, of 3 | In the first round | Ours moves better, of 3 |", "|---|---|---:|---:|---:|---:|",
            *(f"| {name(field)} | {title} | {-strong} | **{yes}** | {old} | {moves} |" for strong, yes, field, title, moves, old in sorted(rows))]


def time_table():
    """Each film's first video beside the first round's of the field, the slowest first; one that couldn't be made has none."""
    first = lambda rows, field: (rows.get(field, {}).get("first") or {}).get("seconds")
    out = ["| The film that it is drawn from | **First video, s** | By the fifty-fourth, s | The first round's film of this field, then and by the fifty-second, s | How people, animals and natural things were made |", "|---|---:|---:|---:|---|"]
    for field in sorted(FILMS, key=lambda f: -(first(TIMES, f) or 1e9)):
        now, old = first(TIMES, field), first(BEFORE, field)
        out.append(f"| {wide.plain(FILMS[field]['title'])} ([{name(field)}](wide/2/{field}/report.md)) | **{f'{now:.0f}' if now else 'refused'}** | {f"{NOW_54[field]['seconds']:.0f}" if field in NOW_54 else '–'} | {f'{old:.0f}, {first(AGAIN, field):.0f}' if old else '–'} | {MADE[field]} |")
    return out


def flat():
    return " ".join(PAGE.read_text().replace("**", "").split())


def test_the_page_has_the_judges_and_the_times_as_recorded():
    page = PAGE.read_text()
    assert "\n".join(best_table()) in page and "\n".join(time_table()) in page


def test_what_the_page_says_of_the_two_rounds_is_so():
    won = lambda rows: {f for f, r in rows.items() if sum(r["rather"]) >= 2}
    both = set(BEST) & set(OLD)
    assert f"in {len(won(BEST))} of {len(BEST)} fields" in flat() and (len(won(BEST)), len(BEST)) == (6, 11)
    assert (len(both), len(won(BEST) & both), len(won(OLD) & both)) == (10, 5, 6) and "five where it was six" in flat()
    assert (len(won(NOW)), len(NOW)) == (6, 10) and "in six of ten fields" in flat()
    assert sum(sum(r["moves"]) >= 2 for r in BEST.values()) == 8 and "in eight of eleven" in flat()
    seconds = sorted((TIMES[f].get("first") or {}).get("seconds", float("inf")) for f in FILMS)
    old = sorted(r["first"]["seconds"] for r in BEFORE.values())
    assert f"{statistics.median(seconds):.0f} s" in flat() and f"{statistics.median(old):.0f} s" in flat()


def test_the_wait_is_shared_out_between_the_engine_and_the_authors():
    middle = lambda rows, films: statistics.median((rows[f].get("first") or {}).get("seconds", float("inf")) for f in films)
    then, before, again, now = middle(BEFORE, BEFORE), middle(BEST_BEFORE, BEST_BEFORE), middle(AGAIN, AGAIN), middle(TIMES, FILMS)
    assert [round(v) for v in (then, before, again, now)] == [12, 11, 29, 158] and round(now/then) == 13 and round(again/then, 1) == 2.5 and round(now/again) == 5
    assert "take 29 s for their first video by the fifty-second (the median of twelve) and took 11 s by the fifty-first" in flat() and "thirteen times as long" in flat()
    longer = sorted(r for f in AGAIN if (r := AGAIN[f]["first"]["seconds"]/BEST_BEFORE[f]["first"]["seconds"]) > 1.1)
    assert (len(longer), f"{longer[0]:.1f}", f"{longer[-1]:.0f}") == (8, "1.7", "6") and "eight of the first twelve take 1.7 to 6 times as long" in (wide.HERE.parent/"README.md").read_text()
    building = [rows["buildings_and_cities"]["first"]["seconds"] for rows in (AGAIN, BEST_BEFORE)]
    assert f"buildings {building[0]:.0f} s where it was {building[1]:.0f}" in flat()


def test_what_the_fifty_fourth_takes_for_them():
    again = [NOW_54.get(f, {}).get("seconds", float("inf")) for f in FILMS]
    slower = {f: NOW_54[f]["seconds"]/TIMES[f]["first"]["seconds"] for f in NOW_54}
    assert f"{statistics.median(again):.0f} s in the middle" in flat() and len(NOW_54) == 11
    assert {f for f, r in slower.items() if r > 1.2} == {"astronomy", "animals_and_people"} and f"astronomy takes {slower['astronomy']:.1f} times as long and animals {slower['animals_and_people']:.1f}" in flat()
    assert {f for f, r in slower.items() if r < 1/1.2} == {"medicine", "music", "buildings_and_cities", "history"} and [f for f, v in NOW_54.items() if v["card"] < 85] == ["buildings_and_cities"]


def test_how_many_would_go_out_as_they_move():
    seen = json.loads((AT/"movement.json").read_text())
    assert {r["shot"] for r in seen} == set(BEST) and sum(r["ship"] for r in seen) == 9 and "nine of eleven" in flat()
    assert {r["shot"] for r in seen if not r["ship"]} == {"history", "language_and_letters"}
    assert sum(r["ship"] for r in json.loads((wide.HERE/"1/movement.json").read_text())) == 6 and "six of twelve" in flat()


if __name__ == "__main__":
    print(*best_table(), "", *time_table(), sep="\n")
