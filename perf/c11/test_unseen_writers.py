import json

from perf.c11 import unseen, unseen_writers as writers


def test_a_set_is_staged_for_two_makers_and_repeats_no_topic(tmp_path):
    shots = writers.stage("0"*40, tmp_path/"set", ["one", "two"], ["1"])
    earlier = {a["topic"] for a in json.loads((unseen.SETS/"1/set.json").read_text())["shots"].values()}
    assert len(shots) == 13 and not earlier & {a["topic"] for a in shots.values()}
    makers = {f: [a["maker"] for a in shots.values() if a["family"] == f] for f in unseen.AIMS}
    assert all(m == ["Claude Opus", "Gemini Neon"]*2 for m in list(makers.values())[:3]) and makers["illustrated film"] == ["Gemini Neon"]
    later = json.loads((tmp_path/"set/then.json").read_text())
    assert set(later) == set(shots)
    for shot, about in shots.items():
        assert {p.name for p in (tmp_path/"set"/shot).iterdir()} == {"brief.txt", "run", ".host"}  # and no word of the second request
        said, silent = (tmp_path/"set"/shot/"brief.txt").read_text(), about["family"] == "3D with light"
        assert writers.phrase(about["topic"]) in said and f"{tmp_path}/set/{shot}/run preview scene.py" in said
        assert ("--rehearse" in said) != silent and (" silent." in said) == silent and "perf/" in said  # named as what they may not read
        assert "changed.py" in later[shot] and (tmp_path/"set"/shot/".host").read_text().strip() in ("one", "two")
    assert json.loads((tmp_path/"set/set.json").read_text())["shots"] == shots


def test_a_topic_has_a_short_name_and_a_phrase():
    assert [writers.name(t) for t in ("ap1-u2c06-circular-motion-orbits", "why a saddle is not a peak", "a bicycle's hub gear")] == ["motion_orbits", "saddle_peak", "hub_gear"]
    assert writers.phrase("ap1-u2c06-circular-motion-orbits") == "circular motion orbits (AP Physics 1)" and writers.phrase("a music box") == "a music box"
