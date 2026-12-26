import json
from pathlib import Path
import subprocess
import sys

import numpy as np
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stretch  # noqa: E402

H, W, N = 108, 192, 8


def picture(y, x):
    """A smooth pattern without a direction in which it repeats soon, codes of 255."""
    v = 120 + 40*np.sin(x/7+y/19) + 35*np.cos(y/9-x/23) + 20*np.sin(x/3.7)*np.cos(y/4.3)
    return np.stack([v, .8*v+20, .6*v+60], -1)


def panned(down, right):
    y, x = np.mgrid[:H, :W].astype(float)
    return np.stack([picture(y-down*t, x-right*t) for t in range(N)])


def test_an_error_that_stands_still_changes_nothing_and_the_standards_own_is_taken_off():
    exact, noise = panned(0, 0), np.random.default_rng(0).standard_normal((N, H, W, 3))
    error = np.full(exact.shape, .5)
    got = stretch.numbers(exact+.5*noise, error, exact+2.)  # `exact` with its stated error, an engine two codes off
    assert got["difference"]["rms"] == pytest.approx(2, abs=.02) and got["change"]["rms"] < .05
    assert got["change"]["oklab"]["worst"] == pytest.approx(got["change"]["oklab_of_a_perfect_one"]["worst"], rel=.35)
    flicker = stretch.numbers(exact, error*0, exact+np.array([1., -1.]*(N//2))[:, None, None, None])
    assert flicker["difference"]["rms"] == 1 and flicker["change"]["rms"] == 2


def test_a_still_that_stands_for_a_video_has_its_edges_where_the_tree_tells_them_apart(tmp_path):
    jobs = tmp_path/"cpp/daemon/jobs/schema/jobs.fbs"
    assert stretch.as_a_video(tmp_path) == ()
    jobs.parent.mkdir(parents=True)
    jobs.write_text("table RenderSettings {\n  // edges: string;\n  look: string;\n}\n")
    assert stretch.as_a_video(tmp_path) == ()
    jobs.write_text("table RenderSettings {\n  look: string;\n  edges: string;\n}\n")
    assert stretch.as_a_video(tmp_path) == ("--edges", "samples")


def test_a_view_that_is_swapped_shows_as_a_tiles_step():
    exact, zero = panned(0, 0), np.zeros((N, H, W, 3))
    engine = exact.copy()
    engine[5:, :80, 100:] += 3
    got = stretch.numbers(exact, zero, engine)["step"]
    assert got["to_frame"] == 5 and got["at"] == [147, 45] and .5 < got["oklab"] < 1.5
    assert stretch.numbers(exact, zero, exact+3)["step"]["oklab"] == 0


def test_a_value_whose_error_nobody_knows_counts_nowhere():
    exact = panned(0, 0)
    error = np.zeros(exact.shape)
    error[:, :4, :, 0] = np.nan
    engine = exact.copy()
    engine[:, :4] += 100
    got = stretch.numbers(exact, error, engine)
    assert got["difference"]["rms"] == 0 and got["unknown"] == pytest.approx(4/H, abs=1e-4)


@pytest.mark.parametrize("down,right", [(0, 0), (1, -3), (.5, 1.25)])
def test_the_eye_goes_along_with_what_moves(down, right):
    exact = panned(down, right)
    moved = stretch.path(100*stretch.oklab(exact), H//2, W//2)
    want = np.array([(down*(t-N//2), right*(t-N//2)) for t in range(N)])
    assert np.abs(moved-want).max() < .12
    seen = stretch.followed(exact, H//2, W//2, moved)
    assert seen.shape == (N, 3*stretch.TILE, 3*stretch.TILE, 3)
    if down == int(down):  # by whole pixels nothing is left of the motion
        assert np.abs(seen-seen[:1]).max() < 1e-9
    here = stretch.followed(exact, H//2, W//2, moved*0)
    assert np.array_equal(here[:, 1::3, 1::3], exact[:, H//2-45:H//2+45, W//2-45:W//2+45])


def test_another_scene_is_told_by_its_values(tmp_path):
    row = {"frame": 3, "nodes": {"7": {"world": [(1.).hex(), (0.).hex()], "visible": True}}}
    other = {"frame": 3, "nodes": {"7": {"world": [(1+1e-12).hex(), (0.).hex()], "visible": True}}}
    third = {"frame": 3, "nodes": {"7": {"world": [(1.1).hex(), (0.).hex()], "visible": True}, "8": {"visible": False}}}
    files = []
    for k, r in enumerate((row, other, third)):
        files.append(tmp_path/f"{k}.jsonl")
        files[-1].write_text(json.dumps(r)+"\n")
    assert stretch.unlike(files[0], files[1]) == {}
    assert stretch.unlike(files[0], files[2]) == {"nodes.7.world": 1, "nodes.8": 1}


def standard(directory, exact):
    for f, p in enumerate(exact, 300):
        (directory/str(f)).mkdir(parents=True)
        (directory/str(f)/"picture.f32").write_bytes((p/255).astype("<f4").tobytes())
        (directory/str(f)/"error.f32").write_bytes(np.full(p.shape, .1, "<f4").tobytes())
        (directory/str(f)/"record.json").write_text(json.dumps(dict(width=W, height=H, frame=f, angle=180, tolerance=.25)))
    (directory/"values.jsonl.zst").write_bytes(subprocess.run(["zstd", "-qc"], input=b'{"frame": 300}\n', stdout=subprocess.PIPE, check=True).stdout)


def test_a_stretch_is_judged_and_shown(tmp_path, monkeypatch):
    exact, drawn = panned(0, 1), tmp_path/"drawn"
    standard(tmp_path/"gearbox", exact)
    (drawn/"delivered").mkdir(parents=True)
    (drawn/"values.jsonl").write_text('{"frame": 300}\n')
    (drawn/"drawn.json").write_text(json.dumps(dict(scene="gearbox", first=300, count=N, fps=60, forms=dict(delivered={}))))
    for f, p in enumerate(exact, 300):
        stretch.write_png(drawn/"delivered"/f"{f}.png", (p+1).round().astype("u1"))
    seen = dict(whole=9.5, place=9., paused=dict(whole=9.4, place=8.))
    monkeypatch.setattr(stretch, "visible", lambda exact, engine, fps, dark=False: seen)
    monkeypatch.setattr(stretch, "viewer", lambda fps, dark=False: lambda a, b: 9.9 if np.array_equal(a, b) else 9.1)
    result = stretch.judge(tmp_path/"gearbox", drawn)
    row = result["judged"]["delivered"]
    assert row["difference"]["rms"] == pytest.approx(1, abs=.08) and result["unlike"] == {}
    assert "| `gearbox`, 8 from 300 | delivered | **9.50, 9.00** | 9.50, 9.00 | 9.10, 9.10 | 9.40, 8.00 | 9.10, " in stretch.table([result])
    probe = subprocess.run(["ffprobe", "-v", "error", "-count_frames", "-show_entries", "stream=width,height,nb_read_frames", "-of", "csv=p=0", drawn/"gearbox-delivered.mp4"],
                           check=True, stdout=subprocess.PIPE, text=True).stdout.strip()
    assert probe == f"{4*W},{4*H},{8*N}"
    again = stretch.compare(tmp_path/"gearbox", drawn/"delivered", 60, tmp_path/"compared")  # the same from folders alone
    for k in ("difference", "change", "step", "parts"):
        assert again["judged"]["delivered"][k] == row[k]
    (tmp_path/"one").mkdir()
    (drawn/"delivered/303.png").rename(tmp_path/"one/303.png")
    still = stretch.compare(tmp_path/"gearbox", tmp_path/"one", 60, tmp_path/"still")
    assert still["judged"]["one"]["change"] is None and "| – | " in stretch.table([still])
    said = json.loads((drawn/"drawn.json").read_text())
    (drawn/"drawn.json").write_text(json.dumps(dict(said, sky_sent_on=.5)))
    with pytest.raises(SystemExit, match="two definitions"):
        stretch.judge(tmp_path/"gearbox", drawn)
    (tmp_path/"gearbox/303/record.json").unlink()
    with pytest.raises(SystemExit, match="has only"):
        stretch.judge(tmp_path/"gearbox", drawn, partly=True)


def test_a_trees_light_is_read_from_its_own_code(tmp_path):
    assert stretch.sent_on(tmp_path) == 0
    (tmp_path/"cpp/eval/src").mkdir(parents=True)
    (tmp_path/"cpp/eval/src/frame_light.h").write_text("inline constexpr double kSkySentOn = .5;\n")
    assert stretch.sent_on(tmp_path) == .5


def test_a_finished_files_frames_stand_beside_the_drawn_ones_of_the_same_number(tmp_path):
    # Grey pictures that say their number, in a lossless file: colour at half the size takes nothing from them.
    tools = tmp_path/"tree/build/release/bin"
    tools.mkdir(parents=True)
    (tmp_path/"all").mkdir()
    grey = np.stack([np.full((36, 64, 3), 40+6*k, "u1") for k in range(20)])
    grey[:, 8:20, 10:30] = 200
    for k, picture in enumerate(grey):
        stretch.write_png(tmp_path/f"all/{k}.png", picture)
    # From frame 10 on there is 3D, and its picture is right only with the blur.
    (tools/"palladion").write_text(f"""#!/bin/sh
[ "$1" = frame ] || exit 0
while [ "$1" != --frame ]; do shift; done
at=$2; to=$4; shift 5
[ $at -lt 10 ] && has=false || has=true
[ $has = false ] && [ "$1" = --shutter-angle ] && at=0
[ $has = true ] && [ "$1" != --shutter-angle ] && at=0
cp {tmp_path}/all/$at.png "$to"; echo "{{\\"tier1\\": $has}}"
""")
    (tools/"palladion").chmod(0o755)
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-framerate", "60", "-i", tmp_path/"all/%d.png", "-vf", "scale=out_color_matrix=bt709:out_range=tv:flags=accurate_rnd,format=yuv420p10le",
                    "-c:v", "ffv1", tmp_path/"movie.mkv"], check=True)
    stretch.file(tmp_path/"tree", tmp_path/"scene.pldn", tmp_path/"movie.mkv", 7, 9, tmp_path/"out")
    for name in ("drawn", "halved", "file"):
        found = stretch.folder(tmp_path/"out"/name)
        assert sorted(found) == list(range(7, 16)) and all(np.abs(p-grey[k]).max() <= 1 for k, (p, _) in found.items()), name
    stretch.file(tmp_path/"tree", tmp_path/"scene.pldn", tmp_path/"movie.mkv", 7, 2, tmp_path/"small", screen="32x18")
    seen = {name: stretch.folder(tmp_path/"small"/name)[7][0] for name in ("drawn", "halved", "file")}
    assert all(p.shape == (18, 32, 3) and np.abs(p-seen["drawn"]).max() <= 2 for p in seen.values()) and np.ptp(seen["drawn"]) > 100


def test_a_files_colour_is_spread_from_where_the_file_says_it_lies(tmp_path):
    # One column of colour samples is red. They lie on the left of their two pixels, so the red is as wide on either side of that pixel.
    tools = tmp_path/"tree/build/release/bin"
    tools.mkdir(parents=True)
    stretch.write_png(tmp_path/"grey.png", np.full((36, 64, 3), 128, "u1"))
    (tools/"palladion").write_text(f"""#!/bin/sh
[ "$1" = frame ] || exit 0
while [ "$1" != --png ]; do shift; done
cp {tmp_path}/grey.png "$2"; echo '{{"tier1": false}}'
""")
    (tools/"palladion").chmod(0o755)
    red = np.full((18, 32), 512, "<u2")
    red[:, 16] = 700
    raw = np.full((36, 64), 500, "<u2").tobytes()+np.full((18, 32), 512, "<u2").tobytes()+red.tobytes()
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-s", "64x36", "-r", "60", "-i", "-", "-chroma_sample_location", "left", "-c:v", "ffv1", tmp_path/"movie.mkv"], input=raw, check=True)
    stretch.file(tmp_path/"tree", tmp_path/"scene.pldn", tmp_path/"movie.mkv", 0, 1, tmp_path/"out")
    line = stretch.folder(tmp_path/"out/file")[0][0][18, :, 0]
    assert line.argmax() == 32 and abs(line[31]-line[33]) <= 1 and line[31]-line[0] == pytest.approx((line[32]-line[0])/2, abs=1.5)


def test_the_page_says_what_the_stills_scored():
    from statistics import mean
    page, d = (stretch.HERE.parent/"stretch.md").read_text(), json.loads((stretch.HERE.parent/"stretch/lit-stills.json").read_text())
    for scene in ("diorama", "hub_gear", "gearbox", "classroom"):
        v = [v for k, v in d["stills"].items() if k.startswith(scene)]
        assert (f"| `{scene}`, {len(v)} | **{mean(x['whole'] for x in v):.2f}** | **{min(x['tiles'][0]['score'] for x in v):.2f}** | {mean(sum(t['score'] < 9.75 for t in x['tiles']) for x in v):.0f} | "
                f"{mean(x['parts']['edges'] for x in v):.2f} | {mean(x['parts']['others'] for x in v):.2f} |") in page
    mirror = json.loads((stretch.HERE.parent/"stretch/mirror.json").read_text())["seen"]
    for row, name in (("only the sky, the engine", "the engine"), ("only the sky, exact", "only the sky, exact"), ("one neighbour, and the sky in that", "1 neighbour(s)"), ("two neighbours in a row", "2 neighbour(s)")):
        assert f"| {row} | " + " | ".join("{whole:.2f}, **{place:.2f}**".format(**mirror[f"{s}, {name}"]) for s in ("gearbox", "classroom")) + " |" in page
    for scene, j in json.loads((stretch.HERE.parent/"stretch/moving.json").read_text())["stretches"].items():
        seen, paused, changing = j["seen"], j["seen"]["paused"], j["parts"]["changing"]
        assert (f"| `{scene}` | {seen['whole']:.2f} | **{seen['place']:.2f}** | {paused['whole']:.2f}, {paused['place']:.2f} | {changing['whole']:.2f}, {changing['place']:.2f} | "
                f"{j['perfect']['place']:.2f} |") in page
    shots = json.loads((stretch.HERE.parent/"stretch/files.json").read_text())["shots"]
    seen = lambda name, k: shots[name][k]["seen"]
    for name in shots:
        assert f"| `{name}` | " + " | ".join(f"{seen(name, f'file, {k}')['whole']:.2f} | {b}{seen(name, f'file, {k}')['place']:.2f}{b} | {seen(name, f'halved, {k}')['place']:.2f}" for k, b in (("bilinear", "**"), ("bicubic", ""))) + " |" in page
    assert len(shots) == 13 and all(seen(n, f"file, {k}")["place"] < 9.75 for n in shots for k in ("bilinear", "bicubic")) and sum(seen(n, "halved, bilinear")["place"] < 9.75 for n in shots) == 11
    own = {n: seen(n, "halved, bilinear")["place"]-seen(n, "file, bilinear")["place"] for n in shots}
    assert set(sorted(own, key=own.get)[-2:]) == {"saddle", "reading_room"} and min(own.values()) > .03 and sorted(own.values())[-3] < .255
