import json
from statistics import median

from perf.c11 import used_daemon as study


def test_a_row_holds_the_middle_of_each_probe_and_what_the_daemon_held():
    row = dict(edits=25, videos=8, projectile=[.86, .9, .84], raindrop=[2.5, 9., 2.4], picture=[.1, .12, .09, .5, .11], memory_mb=3456, gpu_mb=14303, others=.26)
    head, rule, line = study.table(dict(probes=study.PROBES, rows=[row]))
    assert line == "| 25 | 8 | 0.86 | 2.50 | 0.11 | 3,456 | 14,303 | 0.3 |"
    assert head.count("|") == rule.count("|") == line.count("|")


def test_no_edit_of_a_day_comes_twice():
    """A daemon that has seen a text answers from what it kept."""
    for name in (*study.EDITED, "vertex_form"):
        _, _, old, new = study.edit_preview.SCENES[name]
        assert len({new.format(k + 16) for k in range(1, 256-16)}) == 256-17


def test_the_page_says_what_the_record_holds():
    record, raw = json.loads(study.RECORD.read_text()), study.RECORD.with_suffix(".md").read_text()
    assert "\n".join(study.table(record)) in raw
    page, rows = " ".join(raw.replace("**", "").split()), record["rows"]
    assert f"After {rows[-1]['edits']} edits and {rows[-1]['videos']} videos of the library's scenes the daemon is as quick with flat shots as it was at the start" in page and len(rows) == 11
    looks = {k: [median(r[k]) for r in rows] for k in ("projectile", "raindrop", "picture")}
    assert all(max(v) < 1.05*min(v) for v in looks.values()) and [f"{median(v):.{d}f}" for v, d in zip(looks.values(), (2, 1, 2))] == ["0.85", "2.5", "0.10"]
    assert f"grows from {rows[0]['memory_mb']/1000:.1f} to {rows[-1]['memory_mb']/1000:.1f} GB" in page
    assert max(r["others"] for r in rows) < 1 and all(14.2 < r["gpu_mb"]/1000 < 14.4 for r in rows[1:])
    before, others, after = record["unseen"][:5], record["unseen"][5:7], dict(record["unseen"][7:])
    assert [n for n, _ in others] == ["cats", "container_port"] and len(dict(before)["kirchhoff"]) == 8
    said = "it takes {:.1f} to {:.1f} s a video, seven times in a row after the first; after one video of `cats` and one of `container_port` {:.1f}, {:.1f} and {:.1f}."
    assert said.format(*(f(dict(before)["kirchhoff"][1:]) for f in (min, max)), *after["kirchhoff"]) in page
    assert all(abs(median(after[n])/median(dict(before)[n][1:]) - 1) < .04 for n in ("forces", "accumulation")) and "within 4%" in page
    edits, videos = (record["alone"][k] for k in ("edits", "videos"))
    grown = lambda rows, a, b: (dict(rows)[b] - dict(rows)[a])/1000
    assert f"grows by {grown(edits, 0, 200):.1f} GB in the first 200, some {grown(edits, 0, 200)*1000/240:.0f} MB for each edit with the 40 of the looks, and by {grown(edits, 200, 300):.1f} in the next 100" in page
    assert f"The first picture after other work takes {median(r['picture'][0] for r in rows[1:]):.2f} s" in page and 1.2 < median(r["picture"][0]/median(r["picture"][1:]) for r in rows[1:]) < 1.3
    assert f"it grows by {grown(videos, 0, 96):.1f} GB in 96" in page


def test_the_page_says_what_a_heavy_scene_leaves_behind():
    record, raw = json.loads(study.RECORD.read_text()), study.RECORD.with_suffix(".md").read_text()
    assert "\n".join(study.after_heavy(record)) in raw
    alone = [s for run in record["own_sizes"]["after"]["runs"] for i, (n, took, others) in enumerate(run) if n == "kirchhoff" and run[i-1][0] in ("heavy", "rotation") for s in took[1:]]
    assert f"`kirchhoff` takes {min(alone):.1f} to {max(alone):.1f} s there" in raw
    new = {n: v for n, v, *_ in record["later"]["rows"]}
    first = {n: new[f"{n}-changed"][0]-min(new[f"{n}-changed"][1:]) for n in ("kirchhoff", "orbits", "fourier")}
    assert [round(v, 1) for v in first.values()] == [.3, 2.3, 2.5]


def test_a_row_beside_others_work_is_left_out():
    runs = lambda busy: [[["cats", [50.], 0], ["kirchhoff", [5., 4.], busy], ["heavy_first", [8.], .1], ["heavy_last", [6.], .1]]]
    record = dict(own_sizes=dict(before=dict(runs=runs(.2)), after=dict(runs=runs(9.))))
    assert study.after_heavy(record)[0].endswith("| 5.0 4.0 |  |")
