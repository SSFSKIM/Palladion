"""Whole films of two landings: which films, and what counts as slower."""
import ast
import json
import re
import statistics
import subprocess

from perf.c11 import landed

SECONDS = lambda *s, card=90: dict(first=dict(seconds=9., card=card), later=[dict(seconds=v, card=card) for v in s], meter=dict(driver_allocations=60, driver_frees=30))


def test_a_landings_films_are_there_and_go_by_the_commit_before():
    lots = [landed.lot(f"{k:040x}") for k in range(200)]
    assert all(films[0] == landed.ALWAYS and len(set(films)) == 4 and films[1] in landed.LIT and films[3] in landed.FLAT for films in lots)
    assert {f for films in lots for f in films} == {landed.ALWAYS, *landed.LIT, *landed.FLAT}
    assert landed.lot("a"*40) == landed.lot("a"*40)
    for film in (landed.ALWAYS, landed.WARM, *landed.LIT, *landed.FLAT):
        assert (landed.HERE/film/"scene.py").exists(), film


def test_a_landings_films_are_made_from_tracked_files_alone():
    # The gate's checkouts have no .git: they hold what tools/on sent there, and its list says what that was.
    if (sent := landed.HERE.parents[1]/".pld-sync-manifest").is_file():
        tracked = [name.removeprefix("perf/c11/") for name in sent.read_text().splitlines() if name.startswith("perf/c11/")]
    else:
        tracked = subprocess.run(["git", "ls-files", "-z", "."], cwd=landed.HERE, check=True, capture_output=True, text=True).stdout.split("\0")
    for film in (landed.ALWAYS, landed.WARM, *landed.LIT, *landed.FLAT):
        have = {name.rsplit("/", 1)[1] for name in tracked if name.startswith(film+"/")}
        opened = {n.value for n in ast.walk(ast.parse((landed.HERE/film/"scene.py").read_text())) if isinstance(n, ast.Constant) and isinstance(n.value, str)
                  and re.fullmatch(r"\S*\w\.(npz|npy|bin|png|jpg|exr|hdr|json|csv|txt|slang|glb|gltf|obj|svg|vdb|wav|ttf|otf)", n.value)}
        assert not [name for name in opened if name.rsplit("/", 1)[-1] not in have], film


def test_a_film_that_takes_longer_or_is_not_made_is_named_and_an_explained_one_passes():
    before = dict(a=SECONDS(6.7, 6.7), b=SECONDS(10., 10.), c=SECONDS(4., 4.), d=dict(failed="no"), e=SECONDS(3., 3.), f=dict(failed="no pld-ir"))
    now = dict(a=SECONDS(39.2, 39.2, card=24), b=SECONDS(11.9, 11.9), c=dict(failed="refused: 12 GB"), d=SECONDS(5., 5.), e=SECONDS(9., 9.), f=dict(failed="no pld-ir"))
    wrong = landed.slower(before, now, dict(e="hair has two more lobes"))
    assert set(wrong) == {"a", "c", "f"} and "by neither" in wrong["f"] and "5.9 times" in wrong["a"] and "refused: 12 GB" in wrong["c"]
    text = landed.table(dict(before=before, now=now, explained=dict(e="hair has two more lobes"), slower=wrong))
    assert "| a | 6.7 | 39.2 | 90%, 24% | 1.5, 1.5 | 5.9 times as long" in text and "| c | 4.0 | not made |" in text and "| e | 3.0 | 9.0 | 90%, 90% | 1.5, 1.5 | hair has two more lobes |" in text


def fifty_fourth():
    """The twelve films by three landings, from landed-54.json, the one that the fifty-second slowed least and the fifty-fourth most first."""
    films = json.loads(landed.HERE.joinpath("landed-54.json").read_text())["films"]
    s = lambda v: f"{v:.0f}" if v >= 99.5 else f"{v:.1f}"
    rows = [f"| {name.rsplit('/', 1)[1]} | {v['frames']} | {s(v['51'])} | {s(v['52'])} | **{s(v['54']['later'])}** | {s(v['54 quick']['later']) if '54 quick' in v else '–'} | {v['54']['later']/v['52']:.2f} | {v['54']['later']/v['51']:.1f} | {v['card_52']:.0f}%, {v['54']['card']}% |"
            for name, v in sorted(films.items(), key=lambda f: -f[1]["54"]["later"]/f[1]["52"])]
    return films, "\n".join(["| Film | Frames | 51st, s | 52nd, s | 54th, s | with quick light, s | 54th / 52nd | 54th / 51st | Card busy, 52nd and 54th |", "|---|---:|---:|---:|---:|---:|---:|---:|---:|", *rows])


def test_the_page_says_what_the_fifty_fourth_took():
    films, rows = fifty_fourth()
    page = landed.HERE.joinpath("landed.md").read_text()
    assert rows in page
    middle = lambda a, b: statistics.median(b(v)/a(v) for v in films.values())
    assert f"{middle(lambda v: v['51'], lambda v: v['52']):.1f} times as long by the fifty-second and {middle(lambda v: v['51'], lambda v: v['54']['later']):.1f} by the fifty-fourth" in page
    assert [name for name, v in films.items() if v["54"]["later"] > landed.MOST*v["52"]] == ["unseen/2/down_landscape"] and min(v["54"]["card"] for v in films.values()) == 93
