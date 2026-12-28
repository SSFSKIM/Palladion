"""Whole films of two landings: which films, and what counts as slower."""
import ast
import re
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
