import json
from math import log10
import os
from pathlib import Path
import subprocess
import sys

import pytest

from perf.c11 import suite, unseen


def test_the_topics_follow_the_frozen_tree_and_skip_what_was_used():
    first = unseen.draw("0"*40)
    assert {f: len(t) for f, t in first.items()} == {"mathematics": 4, "science": 4, "3D with light": 4, "illustrated film": 1}
    assert first != unseen.draw("1"*40) and first == unseen.draw("0"*40)
    assert {c.split("-")[0] for c in first["science"]} == {"ap1", "ap2", "apchem"} and {c.split("-")[0] for c in first["mathematics"]} == {"calcab", "linalg"}
    topics = {t for family in first.values() for t in family}
    again = {t for family in unseen.draw("0"*40, topics).values() for t in family}
    assert len(topics) == len(again) == 13 and not topics & again


def test_no_tree_draws_a_chapter_of_the_library():
    chapters = {s[1] for s in suite.SHOTS.values()}
    assert "linalg-u4c01-determinants" in chapters
    for n in range(12):  # with the library let in, six draws of ten hold one of its chapters
        assert not chapters & {t for family in unseen.draw(f"{n:040x}").values() for t in family}


def test_a_shot_without_a_video_of_the_new_renderer_is_named_and_not_averaged_in():
    made = lambda seconds, frames, renderer="loop": dict(masters=[dict(seconds=s, frames=frames, rendered=frames//2, renderer=renderer) for s in seconds], changed=dict(wall_s=seconds[0]))
    about = {n: dict(family="science", topic=n) for n in "abcd"}
    rows = dict(a=made((2., 4.), 1800), b=made((9., 9.), 3600), c=made((50., 50.), 1800, "present"), d=dict(nothing={}, failed="no video"))
    s = unseen.score(dict(shots=about, sizes=dict(x=rows)), "x")["science"]
    assert s["shots"] == 2 and s["missing"] == ["c", "d"]
    assert s["seconds"] == 18000*(3+9)/5400 and s["distinct"] == .5 and s["changed"] == 9.


def test_a_film_is_measured_in_each_of_its_shots_where_it_stands_in_the_video(tmp_path):
    assert unseen.parts(tmp_path, 1800) == [(tmp_path/"scene.pldn", 0, 1800, 0)]
    # A film's file names the frames of its own that each shot shows.
    (tmp_path/"scene.film.json").write_text(json.dumps(dict(shots=[dict(name="a", package="a/a.pldn", first=30, end=600), dict(name="b", package="b/b.pldn", first=0, end=900)])))
    assert unseen.parts(tmp_path, 1470) == [(tmp_path/"a/a.pldn", 30, 600, 0), (tmp_path/"b/b.pldn", 0, 900, 570)]


def test_flat_pictures_are_pooled_by_family_and_the_two_files_told_apart():
    pass_ = dict(mse=1., worst=3., over=0, step_mse=1., step_worst=1., step_over=0, delta_e=1.)
    row = lambda luma: dict(frame=1, height=1080, passes=dict(tier0=dict(pass_, mse=2.), coverage2d=dict(pass_, file=[luma, 1., 1.]), eight_bits=dict(file=[4*luma, 1., 1.])))
    about = dict(shots=dict(a=dict(family="science"), b=dict(family="science"), c=dict(family="3D with light")))
    seen = [dict(shot="a", rows=[row(1.)]), dict(shot="b", rows=[row(3.), dict(row(9.), height=2160)]), dict(shot="c", rows=[dict(frame=1, height=1080, refused="pld-both-passes")])]
    found = unseen.accuracy(about, seen, "1920x1080")
    assert list(found) == ["science"] and found["science"]["shots"] == found["science"]["better"] == 2
    assert found["science"]["coverage2d"]["luma"] == pytest.approx(10*log10(255**2/2)) and found["science"]["eight_bits"]["luma"] == pytest.approx(10*log10(255**2/8))


def test_a_shots_script_is_told_from_its_renderer_and_a_missing_video_from_a_slow_one():
    whole = dict(wall_s=10., plan_s=1., draw_s=5., join_s=.5)
    made = dict(nothing=whole, changed=dict(whole, wall_s=8.), masters=[dict(seconds=3., frames=1800, rendered=900, fps=60., renderer="loop")]*2)
    record = dict(shots=dict(a=dict(family="science"), b=dict(family="science")), sizes={"1920x1080": dict(a=made, b=dict(failed="no video")), "3840x2160": dict(a=made, b={})})
    assert unseen.table(record)[-2:] == ["| `a` | 30 | 50% | 30.0 | 30.0 | 10.0 | 3.5 | 8.0 | 1.5 |", "| `b` | – | – | – | – | – | – | – | – |"]
    assert unseen.held(record, "science") == pytest.approx(30*13900/9000)
    record["shots"]["a"].update(maker="one model", level="drawn")
    assert unseen.table(record)[-2].startswith("| `a`, one model, drawn | 30 |") and unseen.families(record)[-1].startswith("| science, *drawn* | 10 |")


def test_a_shot_whose_passes_disagree_stands_with_the_second_quickest_of_four():
    reading = lambda **s: dict(shots=dict.fromkeys("ab"), sizes=dict(x={n: dict(masters=[dict(seconds=v, frames=18000)]*2) for n, v in s.items()}))
    record = reading(a=10., b=20.)
    unseen.settle(record, "x", [reading(a=10.9, b=15.), reading(b=15.5), reading(b=14.)])
    assert record["passes"] == dict(a=[10., 10.9], b=[14., 15., 15.5, 20.])
    assert [unseen.five_minutes(record["sizes"]["x"][n]) for n in "ab"] == [10., 15.]
    with pytest.raises(ValueError, match="don't agree"):
        unseen.settle(reading(a=10.), "x", [reading(a=12.)])


def test_the_newest_landings_tables_go_by_the_first_video_and_leave_out_what_was_not_read():
    row = lambda first, *later: dict(first=dict(seconds=first), masters=[dict(seconds=s, frames=9000) for s in later])
    shots = dict(a=dict(family="science"), b=dict(family="science"))
    small, large = "1920x1080", "3840x2160"
    before = dict(shots=shots, sizes={small: {n: dict(nothing=dict(plan_s=1., draw_s=2., join_s=1.), masters=row(0, 2., 2.)["masters"]) for n in "ab"}})
    now = dict(shots=shots, sizes={small: dict(a=row(3., 1., 1.), b=row(7., 5., 5.)), large: dict(a=row(9., 8., 8.))})
    unseen.settle(now, small, [dict(sizes={small: dict(a=row(4., 1., 1.05))})])
    assert now["sizes"][small]["a"]["firsts"] == [3., 4.]
    beside = row(9., 1., 1.)
    beside["first"]["others"] = 2.5
    unseen.settle(now, small, [dict(sizes={small: dict(a=row(4., 1., 1.05))}), dict(sizes={small: dict(a=beside)})])
    assert now["sizes"][small]["a"]["firsts"] == [3., 4.] and now["sizes"][small]["a"]["disturbed"] == [9.]
    lines = unseen.landings(before, now, dict(shots=dict(b=shots["b"]), sizes={small: dict(b=row(2., 1., 1.))}))
    assert "| science | 10 | 8.0 | **10.5** | 6.0 | 5.5 | – | – |" in lines  # 4K has one of the two: no figure of the family's
    assert lines[-2:] == ["| `a` | 4.0 | **3.5** | 1.0 | has none | 9.0 | 8.0 |", "| `b` | 4.0 | **7.0** | 5.0 | 2.0 | – | – |"]


def test_what_a_daemon_compiled_is_there_for_the_next_one(tmp_path, monkeypatch):
    from perf.c11 import executor, film
    found = []

    def finish(script, out, env, *_):
        kept = Path(env["PALLADION_CACHE_DIR"])/"pipelines"
        found.append(sorted(p.name for p in kept.iterdir()) if kept.exists() else [])
        kept.mkdir(parents=True, exist_ok=True)
        (kept/f"{len(found)}.bin").write_bytes(b"x")
    monkeypatch.setattr(film, "finish", finish)
    monkeypatch.setattr(film, "stage", lambda directory, names: [directory/"scene.py"])
    monkeypatch.setattr(executor, "stop_private", lambda *_: None)
    for reading in ("one", "two"):
        with unseen.warm(tmp_path/reading/"1920x1080/warm", "1920x1080", tmp_path/reading/"blobs"):
            pass
    assert found == [[], ["1.bin"]] and len(list((tmp_path/"pipelines").iterdir())) == 2


def test_a_reading_in_parts_is_packed_whole_and_one_of_two_trees_refused(tmp_path, monkeypatch):
    about = dict(a=dict(family="science"), b=dict(family="science"), c=dict(family="3D with light"))
    (tmp_path/"sets/9").mkdir(parents=True)
    (tmp_path/"sets/9/set.json").write_text(json.dumps(dict(shots=about)))
    monkeypatch.setattr(unseen, "SETS", tmp_path/"sets")
    row = lambda s: dict(masters=[dict(seconds=s, frames=600)]*2)
    def part(name, commit, size, **rows):
        (tmp_path/name).mkdir()
        (tmp_path/name/"reading.json").write_text(json.dumps(dict(set="9", gpu="g", flags=[], complete=True, commit=commit, shots={n: about[n] for n in rows}, sizes={size: {n: row(s) for n, s in rows.items()}})))
        return tmp_path/name
    small, large = "1920x1080", "3840x2160"
    unseen.pack("9", [part("small", "one", small, a=1., b=2., c=3.), part("deep", "two", large, c=30.), part("flat", "two", large, a=10., b=20.)], "reading-later")
    found = json.loads((tmp_path/"sets/9/reading-later.json").read_text())
    assert list(found["shots"]) == ["a", "b", "c"] and found["commits"] == {small: "one", large: "two"}
    assert {n: r["masters"][0]["seconds"] for n, r in found["sizes"][large].items()} == dict(a=10., b=20., c=30.)
    with pytest.raises(ValueError, match="read twice"):
        unseen.pack("9", [tmp_path/"flat", part("again", "two", large, b=1.)], "reading-later")
    with pytest.raises(ValueError, match="two trees"):
        unseen.pack("9", [part("more", "one", large, a=1.), tmp_path/"deep"], "reading-later")


def test_a_shot_that_the_ones_before_it_slow_is_named():
    row = lambda seconds, used: dict(masters=[dict(seconds=seconds)]*2, used=dict(seconds=used))
    found = unseen.slowed(dict(sizes={"1920x1080": dict(orbits=row(5.3, 9.7), rotation=row(1.75, 1.85), quicker=row(3., 2.), ivt=dict(failed="no video")), "3840x2160": dict(orbits=dict(masters=[]))}))
    assert found == dict(orbits=(5.3, 9.7), quicker=(3., 2.))


def test_only_what_was_worked_meanwhile_counts():
    # The daemon's earlier hours don't, nor twice what its threads did; a thread and a process that came and went between two looks do.
    first = {("1",): 5000., ("1", "1"): 5000.}
    then = {("1",): 5002., ("1", "1"): 5000.5, ("1", "9"): 1.5, ("2",): .25, ("2", "2"): .25}
    assert unseen.worked([first, then, {("1",): 5004., ("1", "1"): 5001., ("1", "9"): 3.}]) == (4.25, 3.)
    assert unseen.worked([{}, {}]) == (0, 0)


@pytest.mark.skipif(not Path("/proc/stat").exists(), reason="Linux counts what each thread worked")
def test_a_watched_video_says_what_the_machine_did(tmp_path, monkeypatch):
    fake = tmp_path/"nvidia-smi"
    fake.write_text("#!/bin/sh\necho 10, 90, 50.5, 2000\necho 30, 100, 60.5, 1000\necho Unable to\nexec sleep 60\n")
    fake.chmod(0o755)
    monkeypatch.setenv("PATH", f"{tmp_path}:{os.environ['PATH']}")
    monkeypatch.setattr(unseen.suite, "BIN", Path(sys.executable).resolve().parent)  # so that the interpreter is this build's
    with unseen.load() as found:
        subprocess.run([sys.executable, "-c", "import time\nwhile time.process_time() < .8: pass"], check=True)
    assert {k: found[k] for k in ("gpu", "encoder", "watts", "mhz", "looks")} == dict(gpu=20, encoder=95, watts=55.5, mhz=1500, looks=2)
    assert .1 < found["thread"] <= found["processors"]+.01
    row = dict(load=dict(found, seconds=1.25))
    assert "| `a`, 1080p | 1.2 | 20% | 95% | 56 | 1500 |" in unseen.loads(dict(sizes={"1920x1080": dict(a=row, b={})}))[-1]


def test_the_first_sets_page_says_what_its_record_holds():
    record, seen = (json.loads((unseen.SETS/"1"/f).read_text()) for f in ("reading.json", "pictures.json"))
    raw = unseen.SETS.with_name("unseen-1.md").read_text()
    page = " ".join(raw.replace("**", "").split())
    for table in (unseen.families(record), unseen.table(record), unseen.compared(record, seen)):
        assert "\n".join(table) in raw
    small, large = (unseen.score(record, s) for s in ("1920x1080", "3840x2160"))
    said = [f"{small[f]['seconds']:.0f}" for f in unseen.AIMS]
    assert "mathematics take {} s where 6 is the aim, of science {} for 10, of 3D {} for 60 to 90".format(*said) in page and f"illustrated film {said[3]} for 30" in page
    assert small["mathematics"]["missing"] == large["mathematics"]["missing"] == ["ivt"] and not any(small[f]["missing"] for f in list(unseen.AIMS)[1:])
    maths = small["mathematics"]["distinct"]
    assert f"{maths:.0%} of the mathematics' frames are different pictures, {10500/18000:.0%} of the library's" in page
    assert f"would take {unseen.held(record, 'mathematics'):.1f} s and the science {unseen.held(record, 'science'):.0f}" in page
    rows, wide = record["sizes"]["1920x1080"], record["sizes"]["3840x2160"]
    each = {n: unseen.five_minutes(r)/18*r["masters"][0]["frames"]/r["masters"][0]["rendered"] for n, r in rows.items() if "masters" in r}
    library = 10.3/13.9
    assert each["rotation"] < 1.05*library and [round(each[n]/library) for n in ("orbits", "kirchhoff")] == [2, 12] and round(each["cats"]) == 25
    times = lambda r: unseen.five_minutes(r)/300
    assert [n for n, r in rows.items() if "masters" in r and times(r) > 1] == ["cats"] and (round(times(rows["cats"]), 1), round(times(wide["cats"]), 1)) == (1.5, 6.3)
    port = lambda r: round(r["container_port"]["masters"][0]["seconds"])
    assert f"{port(wide)} s a video against {port(rows)}" in page
    script = lambda r: r["wall_s"] - r["plan_s"] - r["draw_s"] - r["join_s"]
    slow = {n: script(r["nothing"]) for n, r in rows.items() if "nothing" in r and script(r["nothing"]) > 5}
    again = [script(rows[n]["changed"]) for n in slow]
    assert set(slow) == {"forces", "saddle", "reading_room", "container_port"}
    assert f"wait {min(slow.values()):.0f} to {max(slow.values()):.0f} s before a picture is drawn, and {min(again):.0f} to {max(again):.0f} after a small change" in page
    changed = [r["changed"]["kept"] for r in rows.values() if "changed" in r]
    assert (len(changed), changed.count(0)) == (12, 6) and rows["cats"]["changed"]["kept"] == rows["cats"]["masters"][0]["frames"]
    assert record["passes"]["kirchhoff"] == [151.9, 152.4, 156.2, 209.9] and [round(v) for v in record["passes"]["reading_room"]] == [183, 183, 188, 255]
    assert all(p[-1] <= 1.1*p[0] for n, p in record["passes"].items() if n not in ("kirchhoff", "reading_room"))
    flat = [r["passes"] for s in seen for r in s["rows"] if "passes" in r]
    assert len(flat) == 60 and all(p["coverage2d"]["mse"] < p["tier0"]["mse"] for p in flat) and round(max(p["coverage2d"]["worst"] for p in flat)) == 21
    assert sum(all("refused" in r for r in s["rows"]) and bool(s["rows"]) for s in seen) == 7
    q = unseen.accuracy(record, seen, "1920x1080")
    assert [round(q[f]["coverage2d"]["luma"]-q[f]["eight_bits"]["luma"], 1) for f in ("mathematics", "science")] == [2.3, .7]


def test_the_forty_eighths_page_says_what_its_records_hold():
    judged, later, sharp = (json.loads((unseen.SETS/"1"/f"{n}.json").read_text()) for n in ("reading", "reading-48", "reading-48-sharp"))
    raw = unseen.SETS.with_name("unseen-1-48.md").read_text()
    page = " ".join(raw.replace("**", "").split())
    lines = unseen.again(judged, later, sharp)
    for table in ("\n".join(lines).split("\n\n")) + ["\n".join(unseen.loads(later))]:
        assert table in raw
    of = {line.split("|")[1].strip(): [c.strip(" *") for c in line.split("|")[2:-1]] for line in lines if line.startswith("| ") and "→" not in line}
    whole = lambda *cells: tuple(f"{float(c):.0f}" for c in cells)
    aim, before, now, bare, *_ = of["3D with light"]
    assert "take {} s with it, {} without, and took {} before".format(*whole(now, bare, before)) in page
    took = lambda record, size, n: sum(m["seconds"] for m in record["sizes"][size][n]["masters"])/2
    seven = {n: (took(judged, "1920x1080", n), took(later, "1920x1080", n), sharp["sizes"]["1920x1080"][n]["masters"][-1]["seconds"]) for n in sharp["shots"] if n != "orbits"}
    faster = {n: a/c for n, (a, _, c) in seven.items()}
    three = ("kirchhoff", "container_port", "cats")
    assert "makes three of these shots {:.0f} to {:.0f} times as fast".format(min(faster[n] for n in three), max(faster.values())) in page
    others = [1-1/faster[n] for n in seven if n not in three]
    assert len(others) == 4 and f"the other four with 3D in {100*min(others):.0f} to {max(others):.0%} less time" in page
    assert sum(b > a for a, b, _ in seven.values()) == 5 and "costs more than that in five of the seven" in page
    four = [n for n, about in later["shots"].items() if about["family"] == "3D with light"]
    frames = sum(later["sizes"]["1920x1080"][n]["masters"][0]["frames"] for n in four)
    assert f"by that, 3D was at {18000*sum(36 if n == 'container_port' else seven[n][0] for n in four)/frames:.0f} s before, not {float(before):.0f}" in page
    maths = {n: later["sizes"]["1920x1080"][n]["masters"] for n in ("accumulation", "fourier", "vector_spaces")}
    assert "Without it, it takes {:.1f} s, as it did".format(18000*sum(m["seconds"] for r in maths.values() for m in r)/2/sum(r[0]["frames"] for r in maths.values())) in page
    costs = sorted(float(c[3].split()[0]) for c in of.values() if c[3].endswith("times"))
    assert len(costs) == 7 and f"Blur costs these shots {costs[0]} to {costs[-1]} times their time" in page
    for name in ("kirchhoff", "container_port", "cats"):
        assert f"`{name}` {of[f'`{name}`'][0]} → {of[f'`{name}`'][2]}" in page
    change = lambda size, n: took(later, size, n)/took(judged, size, n) - 1
    assert f"`accumulation` {-change('1920x1080', 'accumulation'):.0%} quicker and `vector_spaces` {change('1920x1080', 'vector_spaces'):.0%} slower at 1080p" in page
    wide = [-change("3840x2160", n) for n in ("accumulation", "fourier", "vector_spaces", "orbits", "rotation")]
    assert f"At 4K all five are {100*min(wide):.0f} to {max(wide):.0%} quicker" in page
    deep = [change("3840x2160", n)+1 for n in ("forces", "saddle", "hub_gear", "reading_room", "container_port")]
    assert f"the four of 3D take {min(deep):.1f} to {max(deep):.1f} times what they took before" in page
    small = {n: r["load"] for n, r in later["sizes"]["1920x1080"].items()}
    ours = [small[n] for n in ("forces", "saddle", "hub_gear", "reading_room", "container_port", "cats")]
    assert all(l["gpu"] > 84 and l["watts"] > 69.5 for l in ours) and f"between {min(l['mhz'] for l in ours):,.0f} and {max(l['mhz'] for l in ours):,.0f}" in page
    assert max(l["watts"] for l in ours) < 72.5 and small["ivt"]["gpu"] < 7.5 and min(small[n]["processors"] for n in ("fourier", "ivt")) > 12.5
    assert [round(later["sizes"]["3840x2160"][n]["load"]["encoder"]) for n in ("accumulation", "vector_spaces", "rotation")] == [94, 95, 97]
    assert all(max(m["seconds"] for m in r["masters"]) < 1.04*min(m["seconds"] for m in r["masters"]) for size in later["sizes"].values() for r in size.values())
    starts = [(unseen.script(judged["sizes"]["1920x1080"][n][k]), unseen.script(r[k])) for n, r in later["sizes"]["1920x1080"].items() if n != "ivt" for k in ("nothing", "changed")]
    assert all(b < 1.02*a for a, b in starts)


def test_the_confidence_page_says_how_far_the_unseen_shots_spread():
    first, later = (json.loads((unseen.SETS/"1"/f"{n}.json").read_text()) for n in ("reading", "reading-48"))
    raw = unseen.SETS.with_name("confidence.md").read_text()
    small = unseen.score(first, "1920x1080")
    off = [small[f]["seconds"]/float(unseen.AIMS[f]["library"]) for f in ("mathematics", "science", "illustrated film")]
    assert f"took {min(off):.0f} to {max(off):.0f} times what our library's shots" in " ".join(raw.split())
    five = lambda size, n: unseen.five_minutes(later["sizes"][size][n])
    larger = [five("3840x2160", n)/five("1920x1080", n) for n in later["shots"]]
    assert f"{min(larger):.1f} to {max(larger):.1f} times among the thirteen" in raw
    apart = sorted(p[-1]/p[0]-1 for p in first["passes"].values())
    assert len(apart) == 12 and apart[-3] < .1 and f"{100*apart[-2]:.0f} and {apart[-1]:.0%} apart" in raw


def test_the_first_time_is_told_from_the_later_ones():
    records = [json.loads((unseen.SETS/"1"/f"{n}.json").read_text()) for n in ("reading", "reading-48")]
    lines, pages = unseen.firsts(*records), {n: " ".join(unseen.SETS.with_name(n).read_text().replace("**", "").split()) for n in ("unseen-1-48.md", "unseen-1.md")}
    assert "\n".join(lines) in unseen.SETS.with_name("unseen-1-48.md").read_text()
    maths, science, solid, film = ([c.strip() for c in line.split("|")[2:-1]] for line in lines)
    assert f"takes {maths[2]} s for five minutes of mathematics, not {maths[3]}, and {science[2]} for science, {solid[2]} for 3D and {film[2]} for the film" in pages["unseen-1-48.md"]
    assert f"mathematics {maths[0]} s and not {maths[1]}, of science {science[0]}; the film the same" in pages["unseen-1.md"]
    rows = records[1]["sizes"]["1920x1080"]
    longer = lambda n: (unseen.newly(rows[n]), sum(m["seconds"] for m in rows[n]["masters"])/2)
    assert "`ivt` ({:.1f} s, then {:.1f})".format(*longer("ivt")) in pages["unseen-1-48.md"] and "`fourier` ({:.1f}, {:.1f})".format(*longer("fourier")) in pages["unseen-1-48.md"]
    assert [round(a-b) for a, b in map(longer, ("container_port", "saddle"))] == [8, 11]
    assert unseen.newly(dict(first=dict(seconds=3.), nothing=dict(plan_s=9.))) == 3.


def test_a_shots_first_video_is_another_daemons_who_finds_what_stands_in_for_its_speech(tmp_path, monkeypatch):
    from perf.c11 import executor, film
    sets, said, stopped = tmp_path/"sets", [], []
    (sets/"9").mkdir(parents=True)
    (sets/"9/set.json").write_text(json.dumps(dict(shots=dict(a=dict(family="science"), b=dict(family="science")))))
    monkeypatch.setattr(unseen, "SETS", sets)
    monkeypatch.setattr(film, "host", lambda: dict(commit="c", gpu="g"))
    monkeypatch.setattr(film, "stage", lambda root, names: [root/"scene.py"])
    monkeypatch.setattr(film, "finish", lambda *a: None)
    monkeypatch.setattr(executor, "stop_private", lambda program, env: stopped.append(env["PALLADION_RUNTIME_DIR"]))

    def shot(source, directory, env, size, watched, flags, lean, once):
        silence = Path(env["PALLADION_BLOB_ROOT"])/directory.name
        silence.parent.mkdir(exist_ok=True)
        silence.write_text("")
        return dict(package="scene.pldn", masters=[dict(seconds=1.)]*2)

    def video(package, out, env, size, *flags):
        assert (Path(env["PALLADION_BLOB_ROOT"])/out.parent.name).exists()
        said.append((out.parent.name, env["PALLADION_RUNTIME_DIR"]))
        return dict(seconds=float(len(said)))
    monkeypatch.setattr(unseen, "shot", shot)
    monkeypatch.setattr(unseen, "video", video)
    unseen.read("9", tmp_path/"new", ["1920x1080"])
    rows, (one, other) = json.loads((tmp_path/"new/reading.json").read_text())["sizes"]["1920x1080"], stopped
    assert said == [("a", one), ("a", one), ("b", one), ("b", one), ("a", other), ("b", other)] and one != other
    assert [(r["used"]["seconds"], r["first"]["seconds"]) for r in rows.values()] == [(2., 5.), (4., 6.)]
    unseen.read("9", tmp_path/"lean", ["1920x1080"], lean=True)
    assert [name for name, _ in said[6:]] == ["a", "b"]  # only the other daemon's


def test_a_film_of_many_minutes_can_be_read_by_its_first_video_alone(tmp_path, monkeypatch):
    (tmp_path/"heavy").mkdir()
    (tmp_path/"heavy/scene.py").write_text("import sys, pathlib\nassert '--build' in sys.argv\nout = pathlib.Path(sys.argv[sys.argv.index('--out')+1])\nout.mkdir()\n(out/'scene.pldn').write_text('')\n")
    made = []
    monkeypatch.setattr(unseen, "video", lambda package, out, env, size, *flags: made.append((package.parent.name, out.name)) or dict(seconds=617.))
    assert unseen.shot(tmp_path/"heavy", tmp_path/"kept", dict(os.environ), "1920x1080", watched=True, once=True) == dict(package="scene.pldn", first=dict(seconds=617.))
    assert made == [("written", "master.mp4")]


def test_the_page_says_which_shots_the_others_before_them_slow():
    later, sharp = (json.loads((unseen.SETS/"1"/f"{n}.json").read_text()) for n in ("reading-48", "reading-48-sharp"))
    page, slow = " ".join(unseen.SETS.with_name("unseen-1-48.md").read_text().split()), unseen.slowed(later)
    assert set(slow) == {"accumulation", "hub_gear", "kirchhoff"} and slow["kirchhoff"][1] < slow["kirchhoff"][0]
    assert "`accumulation` takes {1:.1f} s and not {0:.1f}, `hub_gear` {3:.1f} and not {2:.1f}".format(*slow["accumulation"], *slow["hub_gear"]) in page
    bare = lambda n: (sharp["sizes"]["1920x1080"][n]["used"]["seconds"], sharp["sizes"]["1920x1080"][n]["masters"][-1]["seconds"])
    assert "take {:.1f} s and not {:.1f}, and {:.1f} and not {:.1f}".format(*bare("kirchhoff"), *bare("forces")) in page
    assert "two are {:.0f} and {:.0%} slower".format(*(100*(slow["hub_gear"][1]/slow["hub_gear"][0]-1), slow["accumulation"][1]/slow["accumulation"][0]-1)) in unseen.SETS.with_name("confidence.md").read_text()
