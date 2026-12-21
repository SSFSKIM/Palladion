"""Join executable science shots to the original draw, never a substitute chapter."""
import json

from perf.c11 import suite
from perf.c11.panel import scene_roster


def test_science_draw_binds_all_three_movies_to_their_port_and_edit(tmp_path):
    roster = scene_roster.load()
    picks = scene_roster.draw(roster)
    inputs = suite.catalog(["impulse", "thin_film", "squeeze"])
    assert not inputs["gaps"]
    for shot in inputs["shots"]:
        p = shot["project"]
        name = picks.pop(p)
        row = roster[p]
        ref = json.loads((suite.ROOT/shot["script"]).with_name("source.json").read_bytes())
        assert (ref["project"], ref["scene"]) == (p, name)
        sha = ref["reference_sha256"][f"{row['folder']}/{name}.mp4"]
        assert [name, shot["frames"], sha] in row["clips"]
        assert ref["reference_sha256"]["scenes.py"] == row["script_sha256"]
        assert shot["split"] == "development" and shot["fps"] == 30
        path = suite.stage(shot, tmp_path/shot["name"])
        if shot["name"] == "squeeze":
            assert path.with_name("checkpoints.json").is_file()
        suite.edit(shot, path)
    assert not picks
